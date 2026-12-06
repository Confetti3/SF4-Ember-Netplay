mod support;
use ember_reports::{
    event::{self, EVENT_BYTES},
    intake::{self, Kind},
    limits::Gate,
    symbolicate::{Frame, SYMBOL_BYTES, Thread, Walk, WalkStatus},
};
use serde_json::{Value, json};
use std::{path::PathBuf, time::Duration};
use support::{Temp, id, meta, report, worker};

const SYNTHETIC_DEBUG_ID: &str = "00112233445566778899AABBCCDDEEFF1";

fn synthetic(module_name: &str) -> Vec<u8> {
    use minidump::{Minidump, MinidumpModuleList, Module as _};
    use minidump_synth::{
        DumpString, Exception, Memory, Module, SynthMinidump, SystemInfo, Thread, x86_context,
    };
    use test_assembler::{Endian, Section};
    let e = Endian::Little;
    let name = DumpString::new(module_name, e);
    // RSDS with a nonzero GUID, age 1, and debug filename. rust-minidump
    // rejects a nil GUID even with a nonzero age. GUID fields are little-endian;
    // SYNTHETIC_DEBUG_ID is their Breakpad representation with the age appended.
    let cv = Section::with_endian(e)
        .append_bytes(b"RSDS")
        .D32(0x00112233)
        .D16(0x4455)
        .D16(0x6677)
        .append_bytes(&[0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff])
        .D32(1)
        .append_bytes(module_name.as_bytes())
        .D8(0);
    let module = Module::new(e, 0x400000, 0x10000, &name, 0, 0, None).cv_record(&cv);
    let context = x86_context(e, 0x401234, 0x800000);
    let stack = Memory::with_section(Section::with_endian(e).append_repeated(0, 128), 0x800000);
    let thread = Thread::new(e, 7, &stack, &context);
    let mut exception = Exception::new(e);
    exception.thread_id = 7;
    exception.exception_record.exception_code = 0xc0000005;
    exception.exception_record.exception_address = 0x401234;
    exception.exception_record.number_parameters = 2;
    exception.exception_record.exception_information[0] = 0;
    exception.exception_record.exception_information[1] = 0xdeadbeef;
    // Let the thread context drive the stack: an absent exception context is
    // supported by rust-minidump and avoids manual RVA fixups in the fixture.
    exception.thread_context = (0, 0);
    let bytes = SynthMinidump::with_endian(e)
        .add(name)
        .add(cv)
        .add(context)
        .add_module(module)
        .add_thread(thread)
        .add_memory(stack)
        .add_system_info(SystemInfo::new(e).set_platform_id(2))
        .add_exception(exception)
        .finish()
        .unwrap();
    // Validate the shared fixture for every caller before exercising the walk.
    let dump = Minidump::read(bytes.as_slice()).unwrap();
    let modules = dump.get_stream::<MinidumpModuleList>().unwrap();
    let module = modules.module_at_address(0x401234).unwrap();
    assert_eq!(
        module.debug_identifier().unwrap().breakpad().to_string(),
        SYNTHETIC_DEBUG_ID
    );
    let lookup = breakpad_symbols::breakpad_sym_lookup(module).unwrap();
    assert_eq!(
        lookup.cache_rel,
        format!("{module_name}/{SYNTHETIC_DEBUG_ID}/{module_name}.sym")
    );
    bytes
}

#[tokio::test]
async fn synthetic_crash_symbolicated_and_module_offset_events() {
    let temp = Temp::new();
    let symbols = temp.0.join("symbols");
    std::fs::create_dir(&symbols).unwrap();
    let no = worker()
        .walk(
            &synthetic("SSFIV.exe"),
            symbols.clone(),
            Duration::from_secs(2),
        )
        .await;
    assert_eq!(
        no.symbolication(),
        format!("partial: symbols missing for SSFIV.exe/{SYNTHETIC_DEBUG_ID}/SSFIV.exe.sym")
    );
    assert_eq!(no.crash_frames[0].module, "SSFIV.exe");
    assert_eq!(no.crash_frames[0].offset, 0x1234);
    assert!(no.crash_frames[0].function.is_none());
    let id = id(&"a".repeat(32));
    let event: Value = serde_json::from_slice(&event::build(&id, &report(), &no, None)).unwrap();
    assert_eq!(
        event["fingerprint"],
        json!(["{{ default }}", "SSFIV.exe+0x1234"])
    );
    assert_eq!(
        event["exception"]["values"][0]["type"],
        "EXCEPTION_ACCESS_VIOLATION_READ"
    );
    assert_eq!(
        event["exception"]["values"][0]["stacktrace"]["frames"][0]["instruction_addr"],
        "0x401234"
    );
    assert_eq!(
        event["exception"]["values"][0]["stacktrace"]["frames"][0]["in_app"],
        false
    );
    assert!(
        event["exception"]["values"][0]["value"]
            .as_str()
            .unwrap()
            .contains("0xdeadbeef")
    );
    let debug_id = SYNTHETIC_DEBUG_ID;
    let directory = symbols.join("Launcher.exe").join(debug_id);
    std::fs::create_dir_all(&directory).unwrap();
    std::fs::write(directory.join("Launcher.exe.sym"), format!("MODULE windows x86 {debug_id} Launcher.exe\nFILE 0 launcher.cpp\nFUNC 1200 100 0 report_crash\n1200 100 42 0\n")).unwrap();
    let yes = worker()
        .walk(&synthetic("Launcher.exe"), symbols, Duration::from_secs(2))
        .await;
    assert_eq!(yes.symbolication(), "ok");
    assert_eq!(
        yes.crash_frames[0].function.as_deref(),
        Some("report_crash")
    );
    let event: Value = serde_json::from_slice(&event::build(
        &id,
        &report(),
        &yes,
        Some("/state/dumps/a.dmp"),
    ))
    .unwrap();
    assert!(event.get("fingerprint").is_none());
    let f = &event["exception"]["values"][0]["stacktrace"]["frames"][0];
    assert_eq!(f["function"], "report_crash");
    assert_eq!(f["filename"], "launcher.cpp");
    assert_eq!(f["lineno"], 42);
    assert_eq!(f["package"], "Launcher.exe");
    assert_eq!(f["in_app"], true);
    assert_eq!(event["extra"]["minidump_path"], "/state/dumps/a.dmp");
    assert_eq!(event["platform"], "native");
    assert_eq!(event["level"], "error");
    assert_eq!(event["release"], "0.8.0");
    assert_eq!(event["environment"], "beta");
    assert_eq!(event["tags"]["build_id"], "a".repeat(12));
}

// Launcher.exe's symbol file in the store, exactly `bytes` long: the
// synthetic crash's function and line, padded with FILE records.
fn launcher_symbols(symbols: &std::path::Path, bytes: usize) -> PathBuf {
    let directory = symbols.join("Launcher.exe").join(SYNTHETIC_DEBUG_ID);
    std::fs::create_dir_all(&directory).unwrap();
    let mut text =
        format!("MODULE windows x86 {SYNTHETIC_DEBUG_ID} Launcher.exe\nFILE 0 launcher.cpp\n");
    let function = "FUNC 1200 100 0 report_crash\n1200 100 42 0\n";
    let mut index = 1;
    while text.len() + function.len() + 64 < bytes {
        text += &format!("FILE {index} padding{index}.cpp\n");
        index += 1;
    }
    let last = format!("FILE {index} ");
    let fill = bytes - text.len() - function.len() - last.len() - 1;
    text += &format!("{last}{}\n{function}", "p".repeat(fill));
    assert_eq!(text.len(), bytes);
    let path = directory.join("Launcher.exe.sym");
    std::fs::write(&path, text).unwrap();
    path
}

// Sidecar.sym outgrew the first 8 MiB cap: a file just past it now loads, and
// one past the current cap is skipped before it is read.
#[tokio::test]
async fn symbol_files_load_past_the_old_cap_and_stop_at_the_current_one() {
    let temp = Temp::new();
    let symbols = temp.0.join("symbols");
    let path = launcher_symbols(&symbols, 8 * 1024 * 1024 + 1);
    let loaded = worker()
        .walk(
            &synthetic("Launcher.exe"),
            symbols.clone(),
            Duration::from_secs(10),
        )
        .await;
    assert_eq!(loaded.symbolication(), "ok");
    assert_eq!(
        loaded.crash_frames[0].function.as_deref(),
        Some("report_crash")
    );
    std::fs::File::options()
        .write(true)
        .open(&path)
        .unwrap()
        .set_len(SYMBOL_BYTES as u64 + 1)
        .unwrap();
    let skipped = worker()
        .walk(&synthetic("Launcher.exe"), symbols, Duration::from_secs(10))
        .await;
    assert_eq!(
        skipped.symbolication(),
        format!(
            "partial: symbols over budget for Launcher.exe/{SYNTHETIC_DEBUG_ID}/Launcher.exe.sym"
        )
    );
    assert!(skipped.crash_frames[0].function.is_none());
    assert_eq!(skipped.crash_frames[0].offset, 0x1234);
}

// The caps and the worker's memory are only coupled through this test: a file
// just under SYMBOL_BYTES must parse inside the real worker's RLIMIT_AS
// (worker::MEMORY_BYTES), so raising a cap without the limit fails here.
// Linux only: other platforms never walk in a worker.
#[cfg(target_os = "linux")]
#[tokio::test]
async fn symbol_file_at_the_cap_symbolicates_within_the_worker_memory_limit() {
    let temp = Temp::new();
    let symbols = temp.0.join("symbols");
    launcher_symbols(&symbols, SYMBOL_BYTES - 1);
    let walked = worker()
        .walk(&synthetic("Launcher.exe"), symbols, Duration::from_secs(60))
        .await;
    assert_eq!(walked.symbolication(), "ok");
    assert_eq!(
        walked.crash_frames[0].function.as_deref(),
        Some("report_crash")
    );
}

#[cfg(target_os = "linux")]
#[tokio::test]
async fn unreadable_symbols_report_partial_and_log_only_store_relative_name() {
    use std::{
        io::Write,
        os::unix::{fs::PermissionsExt, process::CommandExt},
        process::{Command, Stdio},
    };
    let temp = Temp::new();
    // A root-run test drops only the worker's credentials, so chmod really
    // causes EACCES rather than being bypassed by root's DAC privileges.
    std::fs::set_permissions(&temp.0, std::fs::Permissions::from_mode(0o755)).unwrap();
    let relative = format!("Launcher.exe/{SYNTHETIC_DEBUG_ID}/Launcher.exe.sym");
    let path = temp.0.join(&relative);
    std::fs::create_dir_all(path.parent().unwrap()).unwrap();
    for directory in [
        path.parent().unwrap(),
        path.parent().unwrap().parent().unwrap(),
    ] {
        std::fs::set_permissions(directory, std::fs::Permissions::from_mode(0o755)).unwrap();
    }
    std::fs::write(
        &path,
        format!(
            "MODULE windows x86 {SYNTHETIC_DEBUG_ID} Launcher.exe\nFUNC 1200 100 0 report_crash\n"
        ),
    )
    .unwrap();
    std::fs::set_permissions(&path, std::fs::Permissions::from_mode(0o000)).unwrap();
    let root = unsafe { libc::geteuid() } == 0;
    let executable = if root {
        // A root-owned checkout may be under /root, which nobody cannot
        // traverse. Put only the worker binary in the accessible fixture.
        let executable = temp.0.join("symbolicate-worker");
        std::fs::copy(env!("CARGO_BIN_EXE_ember-reports"), &executable).unwrap();
        std::fs::set_permissions(&executable, std::fs::Permissions::from_mode(0o755)).unwrap();
        executable
    } else {
        PathBuf::from(env!("CARGO_BIN_EXE_ember-reports"))
    };
    let mut command = Command::new(executable);
    command
        .arg("symbolicate")
        .arg(&temp.0)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    if root {
        command.uid(65534).gid(65534);
    }
    let mut child = command.spawn().unwrap();
    child
        .stdin
        .take()
        .unwrap()
        .write_all(&synthetic("Launcher.exe"))
        .unwrap();
    let output = child.wait_with_output().unwrap();
    assert!(output.status.success());
    // An older parent reads this status string directly.
    let raw: Value = serde_json::from_slice(&output.stdout).unwrap();
    assert_eq!(
        raw["status"],
        format!("partial: symbols unreadable for {relative}")
    );
    let walk: Walk = serde_json::from_slice(&output.stdout).unwrap();
    assert_eq!(
        walk.symbolication(),
        format!("partial: symbols unreadable for {relative}")
    );
    assert_eq!(walk.crash_frames[0].module, "Launcher.exe");
    assert_eq!(walk.crash_frames[0].offset, 0x1234);
    assert!(walk.crash_frames[0].function.is_none());
    assert_eq!(
        String::from_utf8(output.stderr).unwrap(),
        format!("ember-reports: symbols unreadable: {relative}\n")
    );
    let event: Value =
        serde_json::from_slice(&event::build(&id(&"a".repeat(32)), &report(), &walk, None))
            .unwrap();
    assert_eq!(event["extra"]["symbolication"], walk.symbolication());
    assert!(!walk.symbolication().contains(temp.0.to_str().unwrap()));
}

#[tokio::test]
async fn failed_walk_preserves_raw_facts_and_worker_slot() {
    let temp = Temp::new();
    let mut bytes = synthetic("SSFIV.exe");
    // Remove only the SystemInfo directory entry by changing its stream type.
    let count = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
    let directory = u32::from_le_bytes(bytes[12..16].try_into().unwrap()) as usize;
    for i in 0..count {
        let p = directory + i * 12;
        if u32::from_le_bytes(bytes[p..p + 4].try_into().unwrap()) == 7 {
            bytes[p..p + 4].copy_from_slice(&0xffff_u32.to_le_bytes());
        }
    }
    let gate = Gate::new(1, 0);
    let ticket = gate
        .start(gate.reserve().unwrap(), Duration::from_secs(1))
        .await
        .unwrap();
    let walk = worker()
        .walk(&bytes, temp.0.clone(), Duration::from_secs(1))
        .await;
    assert_eq!(walk.symbolication(), "walk_failed");
    assert_eq!(walk.code, Some(0xc0000005));
    assert_eq!(walk.address, Some(0xdeadbeef));
    assert_eq!(walk.crash_frames[0].offset, 0x1234);
    assert!(gate.reserve().is_err());
    drop(ticket);
    assert!(gate.reserve().is_ok());
}

#[tokio::test]
async fn input_budget_preserves_exception_without_walking_excess_threads() {
    let temp = Temp::new();
    let mut bytes = synthetic("SSFIV.exe");
    let count = u32::from_le_bytes(bytes[8..12].try_into().unwrap()) as usize;
    let directory = u32::from_le_bytes(bytes[12..16].try_into().unwrap()) as usize;
    for i in 0..count {
        let p = directory + i * 12;
        if u32::from_le_bytes(bytes[p..p + 4].try_into().unwrap()) == 3 {
            let offset = u32::from_le_bytes(bytes[p + 8..p + 12].try_into().unwrap()) as usize;
            bytes[offset..offset + 4].copy_from_slice(&129_u32.to_le_bytes());
        }
    }
    let walk = worker()
        .walk(&bytes, temp.0.clone(), Duration::from_secs(1))
        .await;
    assert_eq!(walk.symbolication(), "input_budget");
    assert_eq!(walk.code, Some(0xc0000005));
    assert_eq!(walk.address, Some(0xdeadbeef));
}

#[test]
fn event_order_thread_truncation_problem_and_size_cap() {
    let mut report = report();
    let make_frame = |i| Frame {
        instruction: i,
        module: "Sidecar.dll".into(),
        offset: i,
        function: Some(format!("frame_{i}")),
        filename: Some("source.cpp".into()),
        line: Some(10),
    };
    let walk = Walk {
        crash_frames: (0..80).map(make_frame).collect(),
        threads: vec![Thread {
            id: 2,
            frames: (100..180).map(make_frame).collect(),
        }],
        status: WalkStatus::Ok,
        ..Walk::default()
    };
    for name in intake::SF4_LOGS.names() {
        report
            .logs
            .insert(name.into(), "\0\u{1}\"\\界".repeat(20000));
    }
    let bytes = event::build(&id(&"b".repeat(32)), &report, &walk, None);
    assert!(bytes.len() < EVENT_BYTES);
    let value: Value = serde_json::from_slice(&bytes).unwrap();
    let frames = value["exception"]["values"][0]["stacktrace"]["frames"]
        .as_array()
        .unwrap();
    assert_eq!(frames.len(), 64);
    assert_eq!(frames[0]["function"], "frame_63");
    assert_eq!(frames[63]["function"], "frame_0");
    assert_eq!(
        value["threads"]["values"][0]["stacktrace"]["frames"]
            .as_array()
            .unwrap()
            .len(),
        64
    );
    for name in intake::SF4_LOGS.names() {
        let tail = value["extra"]["logs"][name].as_str().unwrap();
        assert!(report.logs[name].ends_with(tail));
        assert!(tail.len() < report.logs[name].len());
    }
    report.meta.kind = Kind::Problem;
    let value: Value = serde_json::from_slice(&event::build(
        &id(&"b".repeat(32)),
        &report,
        &Walk::default(),
        None,
    ))
    .unwrap();
    assert_eq!(value["message"], report.meta.comment.unwrap());
    assert_eq!(value["level"], "warning");
    assert!(value.get("exception").is_none());
}

#[test]
fn auxiliary_threads_fill_the_budget_exactly_in_order() {
    let frames: Vec<Frame> = (0..64)
        .map(|i| Frame {
            instruction: 0x401000 + i,
            module: "SSFIV.exe".into(),
            offset: 0x1000 + i,
            function: Some(format!("{:0>256}", i)),
            filename: Some("source.cpp".into()),
            line: Some(10),
        })
        .collect();
    let walk = Walk {
        threads: (100..228)
            .map(|id| Thread {
                id,
                frames: frames.clone(),
            })
            .collect(),
        status: WalkStatus::Ok,
        ..Walk::default()
    };
    let bytes = event::build(&id(&"d".repeat(32)), &report(), &walk, None);
    let value: Value = serde_json::from_slice(&bytes).unwrap();
    assert_eq!(value["extra"]["threads_truncated"], true);
    let kept = value["threads"]["values"].as_array().unwrap();
    assert!(!kept.is_empty() && kept.len() < walk.threads.len());
    for (thread, id) in kept.iter().zip(100..) {
        assert_eq!(thread["id"], id);
    }
    // The 64 KiB reserve is measured before the truncation marker is added.
    // Every thread serializes to the same size, so the next one must not fit.
    let budget = EVENT_BYTES - 64 * 1024;
    let measured = bytes.len() - r#","threads_truncated":true"#.len();
    let thread = serde_json::to_vec(&kept[0]).unwrap().len();
    assert!(measured < budget);
    assert!(measured + 1 + thread >= budget);
}

#[test]
fn events_are_tagged_with_the_product_whose_logs_the_report_carries() {
    let tag = |names: &[&str]| {
        let mut report = report();
        for name in names {
            report.logs.insert((*name).into(), "kind=exit
".into());
        }
        let bytes = event::build(&id(&"d".repeat(32)), &report, &Walk::default(), None);
        let event: Value = serde_json::from_slice(&bytes).unwrap();
        event["tags"]["product"].clone()
    };
    assert_eq!(tag(&["sf4e.log"]), "sf4");
    assert_eq!(tag(&["launcher.log", "sf4e-crash.log", "sf4-net.log"]), "sf4");
    assert_eq!(tag(&["launcher.log", "sfv_ember.log"]), "sfv");
    assert_eq!(tag(&["sfv_ember-crash.log"]), "sfv");
    assert_eq!(tag(&["sfxt.log"]), "sfxt");
    assert_eq!(tag(&["sfxt-launcher.log"]), "sfxt");
    assert_eq!(tag(&["sfxt-launcher.log", "sfxt-crash.log", "sf4-net.log"]), "sfxt");
    // SF4 and SFV both write launcher.log, and the helper's log is shared:
    // neither names a product.
    assert_eq!(tag(&["launcher.log"]), "unknown");
    assert_eq!(tag(&["launcher.log", "sf4-net.log"]), "unknown");
    assert_eq!(tag(&[]), "unknown");
}

#[test]
fn sfxt_dumpless_crash_takes_its_module_from_sfxt_crash_log() {
    let mut report = report();
    report.meta.crash_address = Some("0x6CAB16B4".into());
    report.logs.insert(
        "sfxt-crash.log".into(),
        "[2026-12-05 19:10:27.199] code=0xC0000005 (access violation) address=0x6CAB16B4 module=SfxtSidecar.dll+0x1716B4 thread=328
"
            .into(),
    );
    let bytes = event::build(&id(&"c".repeat(32)), &report, &Walk::default(), None);
    let event: Value = serde_json::from_slice(&bytes).unwrap();
    assert_eq!(event["tags"]["product"], "sfxt");
    assert_eq!(
        event["fingerprint"],
        json!(["{{ default }}", "SfxtSidecar.dll+0x1716b4"])
    );
    let frame = &event["exception"]["values"][0]["stacktrace"]["frames"][0];
    assert_eq!(frame["package"], "SfxtSidecar.dll");
    assert_eq!(frame["instruction_addr"], "0x6cab16b4");
    assert_eq!(frame["in_app"], true);
}

#[test]
fn dumpless_crash_takes_its_module_from_the_crash_log() {
    let fingerprint = |report: &intake::Report| {
        let event: Value = serde_json::from_slice(&event::build(
            &id(&"c".repeat(32)),
            report,
            &Walk::default(),
            None,
        ))
        .unwrap();
        (
            event["fingerprint"].clone(),
            event["exception"]["values"][0]["stacktrace"]["frames"][0].clone(),
        )
    };
    let mut report = report();
    report.meta.crash_address = Some("0x6CAB16B4".into());
    // An older crash at another load address, then this one.
    report.logs.insert(
        "sf4e-crash.log".into(),
        "[secret] code=0xC0000005 (access violation) address=0x64B016B4 module=Other.dll+0x10 thread=1 message=read of 0x00000000\n\
         last log lines:\n\
         [2026-10-15 19:10:27.199] [sf4e] [critical] Crash: [secret] code=0xC0000005 (access violation) address=0x6CAB16B4 module=Sidecar.dll+0x1716B4 thread=328 message=read of 0x00000000\n"
            .into(),
    );
    let (print, frame) = fingerprint(&report);
    assert_eq!(print, json!(["{{ default }}", "Sidecar.dll+0x1716b4"]));
    assert_eq!(frame["package"], "Sidecar.dll");
    assert_eq!(frame["in_app"], true);
    assert_eq!(frame["instruction_addr"], "0x6cab16b4");
    // Another load of the same DLL groups with it.
    report.meta.crash_address = Some("0x514D16B4".into());
    report.logs.insert(
        "sf4e-crash.log".into(),
        "x address=0x514D16B4 module=Sidecar.dll+0x1716B4 thread=2\n".into(),
    );
    assert_eq!(
        fingerprint(&report).0,
        json!(["{{ default }}", "Sidecar.dll+0x1716b4"])
    );
    // No line for this address, or a name that is not a module: the raw address.
    for log in [
        "x address=0x11111111 module=Sidecar.dll+0x1716B4\n",
        "x address=0x514D16B4 module=C:\\path\\Sidecar.dll+0x1716B4\n",
        "x address=0x514D16B4 module=+0x1716B4\n",
        "x address=0x514D16B4 module=Sidecar.dll\n",
    ] {
        report.logs.insert("sf4e-crash.log".into(), log.into());
        assert_eq!(
            fingerprint(&report).0,
            json!(["{{ default }}", "unknown+0x514d16b4"])
        );
    }
    // Only the newest line at this address counts: an older crash there never
    // names this one, whether the newest names another module or none.
    report.logs.insert(
        "sf4e-crash.log".into(),
        "x address=0x514D16B4 module=Other.dll+0x10\nx address=0x514D16B4 module=Sidecar.dll+0x1716B4\n"
            .into(),
    );
    assert_eq!(
        fingerprint(&report).0,
        json!(["{{ default }}", "Sidecar.dll+0x1716b4"])
    );
    for newest in [
        "x address=0x514D16B4 module=?+0x0\n",
        "x address=0x514D16B4 module=Sidecar.dll\n",
    ] {
        report.logs.insert(
            "sf4e-crash.log".into(),
            format!("x address=0x514D16B4 module=Sidecar.dll+0x1716B4\n{newest}"),
        );
        assert_eq!(
            fingerprint(&report).0,
            json!(["{{ default }}", "unknown+0x514d16b4"])
        );
    }
    report.logs.clear();
    assert_eq!(
        fingerprint(&report).0,
        json!(["{{ default }}", "unknown+0x514d16b4"])
    );
    // SFV Ember's crash record is read the same way.
    report.meta.crash_address = Some("0x7FF812332BD0".into());
    report.logs.insert(
        "sfv_ember-crash.log".into(),
        "kind=unhandled_exception code=0xC0000005 (access violation) address=0x7FF812332BD0 module=sfv_ember.dll+0x32BD0 thread=9\n"
            .into(),
    );
    assert_eq!(
        fingerprint(&report).0,
        json!(["{{ default }}", "sfv_ember.dll+0x32bd0"])
    );
}

// The 1.5.7 service's contract: `server/ember-reports/src/intake.rs` at
// `origin/release`, copied here so that a client change can never ask for more
// than the service players' reports go to today. Reports from a new client
// must pass these rules unchanged; the current service then reads more from
// them, never the other way round.
mod released_contract {
    use serde_json::Value;
    use std::collections::BTreeMap;

    pub const KINDS: [&str; 2] = ["crash", "problem"];
    pub const META_FIELDS: [&str; 11] = [
        "schema",
        "kind",
        "app_version",
        "channel",
        "build_id",
        "source_revision",
        "windows_version",
        "exit_code",
        "exception_code",
        "crash_address",
        "comment",
    ];
    pub const LOG_NAMES: [&str; 4] = ["sf4e.log", "launcher.log", "sf4e-crash.log", "sf4-net.log"];
    pub const LOG_BYTES: usize = 192 * 1024;
    pub const META_BYTES: usize = 16 * 1024;
    pub const BODY_BYTES: usize = 5 * 1024 * 1024;

    pub fn accepts(meta: &Value, logs: &BTreeMap<String, String>) -> bool {
        let fields = meta.as_object().unwrap();
        fields.keys().all(|key| META_FIELDS.contains(&key.as_str()))
            && KINDS.contains(&meta["kind"].as_str().unwrap())
            && serde_json::to_vec(meta).unwrap().len() <= META_BYTES
            && logs.len() <= 4
            && logs
                .iter()
                .all(|(name, text)| LOG_NAMES.contains(&name.as_str()) && text.len() <= LOG_BYTES)
            && logs.values().map(String::len).sum::<usize>() <= BODY_BYTES
    }
}

const BEFORE_SIGNAL: &str =
    "report: kind=start_failure phase=before_signal hint=outside_steam game_log=absent\n";
const AFTER_SIGNAL: &str =
    "report: kind=start_failure phase=after_signal hint=steam_appid_missing,outside_steam\n";

// An event for what a client sends: the original schema 1 metadata with the
// given changes (no fault facts unless a change adds them), an optional
// launcher.log and an optional crash log, no dump and no walk.
fn named(changes: Value, launcher: Option<&str>, crash_log: Option<&str>) -> Value {
    let mut m = meta();
    let object = m.as_object_mut().unwrap();
    object.remove("exception_code");
    object.remove("crash_address");
    for (key, value) in changes.as_object().unwrap() {
        object.insert(key.clone(), value.clone());
    }
    let mut report = intake::Report {
        meta: serde_json::from_value(m).unwrap(),
        logs: Default::default(),
        minidump: None,
    };
    for (name, text) in [("launcher.log", launcher), ("sf4e-crash.log", crash_log)] {
        if let Some(text) = text {
            report.logs.insert(name.into(), text.into());
        }
    }
    assert!(released_contract::accepts(
        &serde_json::to_value(&report.meta).unwrap(),
        &report.logs
    ));
    serde_json::from_slice(&event::build(
        &id(&"e".repeat(32)),
        &report,
        &Walk::default(),
        None,
    ))
    .unwrap()
}
fn title(event: &Value) -> (String, String) {
    let exception = &event["exception"]["values"][0];
    (
        exception["type"].as_str().unwrap().to_owned(),
        exception["value"].as_str().unwrap().to_owned(),
    )
}

#[test]
fn a_crash_without_a_stack_is_named_by_its_code_and_module_offset() {
    let log = |address: &str| format!("x address={address} module=Sidecar.dll+0x1716B4 thread=2\n");
    let first = named(
        json!({ "exception_code": "0xc0000005", "crash_address": "0x6CAB16B4" }),
        None,
        Some(&log("0x6CAB16B4")),
    );
    // Another load of the DLL puts the fault at another address: same title, same issue.
    let second = named(
        json!({ "exception_code": "0xc0000005", "crash_address": "0x514D16B4" }),
        None,
        Some(&log("0x514D16B4")),
    );
    assert_eq!(
        title(&first),
        (
            "EXCEPTION_ACCESS_VIOLATION".into(),
            "EXCEPTION_ACCESS_VIOLATION at Sidecar.dll+0x1716b4".into()
        )
    );
    assert_eq!(title(&first), title(&second));
    assert_eq!(
        first["fingerprint"],
        json!(["{{ default }}", "Sidecar.dll+0x1716b4"])
    );
    assert_eq!(first["fingerprint"], second["fingerprint"]);
    assert_eq!(first["level"], "error");
}

#[test]
fn a_start_failure_travels_as_a_crash_and_is_its_own_issue() {
    let launcher = format!("{BEFORE_SIGNAL}Started\n");
    let before = named(json!({ "exit_code": 255 }), Some(&launcher), None);
    assert_eq!(
        title(&before),
        (
            "Start failure".into(),
            "exit 0xFF before the start-up signal".into()
        )
    );
    assert_eq!(
        before["fingerprint"],
        json!(["{{ default }}", "start_failure:0xff:before_signal"])
    );
    assert_eq!(before["tags"]["kind"], "start_failure");
    assert_eq!(before["tags"]["phase"], "before_signal");
    assert_eq!(before["tags"]["exit_code"], "0x000000ff");
    assert_eq!(before["extra"]["hint"], "outside_steam");
    assert_eq!(before["extra"]["game_log"], "absent");
    assert_eq!(before["extra"]["phase"], "before_signal");
    // The header stays in the stored log, where the released service keeps it too.
    assert!(
        before["extra"]["logs"]["launcher.log"]
            .as_str()
            .unwrap()
            .starts_with("report: kind=start_failure")
    );
    // Not an error of the game's code, and no free text.
    assert_eq!(before["level"], "warning");
    assert!(before.get("message").is_none());

    let launcher = format!("{AFTER_SIGNAL}Started\n");
    let after = named(json!({ "exit_code": 255 }), Some(&launcher), None);
    assert_eq!(
        title(&after),
        (
            "Start failure".into(),
            "exit 0xFF after the start-up signal".into()
        )
    );
    assert_eq!(
        after["fingerprint"],
        json!(["{{ default }}", "start_failure:0xff:after_signal"])
    );
    assert_ne!(before["fingerprint"], after["fingerprint"]);
    assert_eq!(after["extra"]["hint"], "steam_appid_missing,outside_steam");
    assert!(after["extra"].get("game_log").is_none());

    // A record the game wrote on its way out (a code and an address) does not
    // move the report into a crash's issue.
    let recorded = named(
        json!({ "exit_code": 255, "exception_code": "0xff", "crash_address": "0x401234" }),
        Some(&launcher),
        None,
    );
    assert_eq!(recorded["fingerprint"], after["fingerprint"]);
    assert_eq!(title(&recorded).0, "Start failure");

    // A header without a phase or an exit code.
    let unknown = named(json!({}), Some("report: kind=start_failure\n"), None);
    assert_eq!(
        title(&unknown),
        ("Start failure".into(), "no exit code".into())
    );
    assert_eq!(
        unknown["fingerprint"],
        json!(["{{ default }}", "start_failure:none:unknown"])
    );
}

#[test]
fn only_the_first_line_of_launcher_log_is_a_header() {
    for launcher in [
        "Started\nreport: kind=start_failure phase=before_signal\n",
        " report: kind=start_failure phase=before_signal\n",
        "report: kind=Start_Failure phase=before_signal\n",
        "report: kind=start_failure\u{0}\n",
    ] {
        let event = named(json!({ "exit_code": 255 }), Some(launcher), None);
        assert_eq!(title(&event).0, "Game exit 0xFF", "{launcher:?}");
        assert_eq!(event["tags"]["kind"], "crash");
    }
    // Invalid values and unknown keys are dropped, valid fields kept.
    let event = named(
        json!({ "exit_code": 255 }),
        Some("report: kind=start_failure phase=Before-signal hint=outside_steam extra=1\n"),
        None,
    );
    assert_eq!(event["tags"]["kind"], "start_failure");
    assert!(event["tags"].get("phase").is_none());
    assert_eq!(event["extra"]["hint"], "outside_steam");
    // A typed report never takes a header.
    let problem = named(json!({ "kind": "problem" }), Some(BEFORE_SIGNAL), None);
    assert!(problem.get("exception").is_none());
    assert_eq!(problem["tags"]["kind"], "problem");
}

#[test]
fn a_start_failure_report_passes_the_released_intake() {
    // What the launcher sends: schema 1 metadata only, kind crash, and the
    // header on the first line of a launcher.log cut to leave room for it.
    let header = BEFORE_SIGNAL;
    let reserve = 256;
    let launcher = format!(
        "{header}{}",
        "x".repeat(released_contract::LOG_BYTES - reserve)
    );
    assert!(header.len() <= reserve);
    let mut m = meta();
    let object = m.as_object_mut().unwrap();
    object.remove("exception_code");
    object.remove("crash_address");
    object.insert("exit_code".into(), json!(255));
    let logs = [
        ("launcher.log".to_owned(), launcher),
        ("sf4e-crash.log".to_owned(), "kind=exit\n".to_owned()),
    ]
    .into_iter()
    .collect();
    assert!(released_contract::accepts(&m, &logs));
    // And the contract does refuse what the new client must not send.
    let mut field = m.clone();
    field["phase"] = json!("before_signal");
    assert!(!released_contract::accepts(&field, &logs));
    let mut kind = m;
    kind["kind"] = json!("start_failure");
    assert!(!released_contract::accepts(&kind, &logs));
}

#[test]
fn a_frozen_game_and_other_exits_are_named_by_their_exit_code() {
    let frozen = named(json!({ "exit_code": 0xCFFF_FFFF_u32 }), None, None);
    assert_eq!(
        title(&frozen),
        ("Game frozen".into(), "exit 0xCFFFFFFF".into())
    );
    assert_eq!(
        frozen["fingerprint"],
        json!(["{{ default }}", "exit:0xcfffffff"])
    );
    assert_eq!(frozen["tags"]["kind"], "crash");
    assert_eq!(frozen["tags"]["exit_code"], "0xcfffffff");

    let fail_fast = named(json!({ "exit_code": 0xC000_0409_u32 }), None, None);
    assert_eq!(
        title(&fail_fast),
        ("Game exit 0xC0000409".into(), "exit 0xC0000409".into())
    );
    assert_eq!(
        fail_fast["fingerprint"],
        json!(["{{ default }}", "exit:0xc0000409"])
    );
    assert_ne!(frozen["fingerprint"], fail_fast["fingerprint"]);
}

#[test]
fn a_crash_with_nothing_known_keeps_its_old_title() {
    let unknown = named(json!({}), None, None);
    assert_eq!(
        title(&unknown),
        ("Native crash".into(), "Native crash".into())
    );
    assert!(unknown.get("fingerprint").is_none());
    // An exception code without an address is still named by the code, as before.
    let coded = named(
        json!({ "exception_code": "0xc0000005", "exit_code": 0xC000_0005_u32 }),
        None,
        None,
    );
    assert_eq!(title(&coded).0, "EXCEPTION_ACCESS_VIOLATION");
    assert!(coded.get("fingerprint").is_none());
    // A typed report is still a message with no exception.
    let problem = named(json!({ "kind": "problem" }), None, None);
    assert!(problem.get("exception").is_none());
    assert_eq!(problem["message"], "It stopped after joining.");
    assert!(problem.get("fingerprint").is_none());
}
