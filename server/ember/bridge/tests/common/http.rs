//! What the tests' browsers have in common: the address they are known by
//! and the cookies a response sets.

/// The address a test's browser is known by, through the loopback proxy's
/// `X-Real-IP`.
pub const BROWSER: &str = "203.0.113.9";

/// The whole of what `response` says of cookie `name`, after its `=`:
/// the value and the attributes.
pub fn set_cookie_line(response: &reqwest::Response, name: &str) -> Option<String> {
    let prefix = format!("{name}=");
    response
        .headers()
        .get_all("set-cookie")
        .iter()
        .filter_map(|value| value.to_str().ok())
        .find_map(|value| value.strip_prefix(prefix.as_str()))
        .map(str::to_owned)
}

/// The value of cookie `name` that `response` sets.
pub fn set_cookie(response: &reqwest::Response, name: &str) -> Option<String> {
    set_cookie_line(response, name).map(|line| value_of(&line).to_owned())
}

/// The value in a cookie's text, before its attributes.
pub fn value_of(cookie: &str) -> &str {
    cookie.split(';').next().unwrap_or_default()
}
