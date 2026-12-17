//! `ember-short [--listen 127.0.0.1:47810]`
//!
//! Serves the short invitation store on a loopback address for nginx to
//! proxy. It writes no request log.
use std::{net::SocketAddr, path::PathBuf, process::ExitCode, time::Duration};

use ember_short::{AppState, Limits, SWEEP_INTERVAL_SECS, serve_until, system_clock};

const DEFAULT_LISTEN: &str = "127.0.0.1:47810";
const USAGE: &str = "usage: ember-short [--listen 127.0.0.1:47810]";

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let listen = match args
        .iter()
        .map(String::as_str)
        .collect::<Vec<_>>()
        .as_slice()
    {
        [] => DEFAULT_LISTEN.to_owned(),
        ["--listen", address] => (*address).to_owned(),
        _ => return fail(USAGE),
    };
    let Ok(address) = listen.parse::<SocketAddr>() else {
        return fail("--listen needs an address and port, such as 127.0.0.1:47810");
    };
    // nginx terminates TLS and sets X-Real-IP; a public bind would let any
    // client choose the address it is counted under.
    if !address.ip().is_loopback() {
        return fail("--listen must be a loopback address");
    }
    let directory = match online_directory(std::env::var_os("EMBER_ONLINE_DIR").map(PathBuf::from))
    {
        Ok(directory) => directory,
        Err(error) => return fail(error),
    };
    let runtime = match tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .enable_all()
        .build()
    {
        Ok(runtime) => runtime,
        Err(error) => return fail(&error.to_string()),
    };
    match runtime.block_on(serve(address, directory)) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => fail(&error),
    }
}

fn fail(message: &str) -> ExitCode {
    eprintln!("ember-short: {message}");
    ExitCode::FAILURE
}

fn online_directory(root: Option<PathBuf>) -> Result<Option<PathBuf>, &'static str> {
    if root
        .as_ref()
        .is_some_and(|p| !p.is_absolute() || !p.is_dir())
    {
        return Err("EMBER_ONLINE_DIR must be an existing absolute directory");
    }
    Ok(root)
}

async fn serve(address: SocketAddr, directory: Option<PathBuf>) -> Result<(), String> {
    let state = AppState::new(Limits::default(), system_clock());
    let listener = tokio::net::TcpListener::bind(address)
        .await
        .map_err(|error| format!("cannot listen on {address}: {error}"))?;
    let sweeper = state.clone();
    tokio::spawn(async move {
        let mut tick = tokio::time::interval(Duration::from_secs(SWEEP_INTERVAL_SECS));
        loop {
            tick.tick().await;
            sweeper.sweep();
        }
    });
    eprintln!("ember-short: listening on {address}");
    serve_until(listener, state, shutdown(), directory)
        .await
        .map_err(|error| error.to_string())
}

async fn shutdown() {
    #[cfg(unix)]
    {
        let mut terminate =
            match tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate()) {
                Ok(signal) => signal,
                Err(_) => {
                    let _ = tokio::signal::ctrl_c().await;
                    return;
                }
            };
        tokio::select! {
            _ = terminate.recv() => {}
            _ = tokio::signal::ctrl_c() => {}
        }
    }
    #[cfg(not(unix))]
    {
        let _ = tokio::signal::ctrl_c().await;
    }
}

#[test]
fn count_directory_is_optional_but_must_be_valid_when_configured() {
    assert_eq!(online_directory(None), Ok(None));
    assert!(online_directory(Some(PathBuf::from("."))).is_err());
    assert!(online_directory(Some(std::env::current_exe().unwrap())).is_err());
    let dir = std::env::current_dir().unwrap();
    assert_eq!(online_directory(Some(dir.clone())), Ok(Some(dir)));
}
