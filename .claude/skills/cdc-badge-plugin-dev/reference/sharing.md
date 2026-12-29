# Contacts, a server on the badge, plugin features

Three smaller families. Sources of truth:
`vendor/cdc-badge-plugins/sdk/cdc-badge-plugin/src/{vcard,net,feature}.rs`. Messages
between badges are in `connectivity.md` (`msg`).

## vcard (capability `vcard`)

The badge's own contact card and the received ones, as vCard 4.0 text. Received
cards are addressed by their place in the sorted list, which changes after every
write: read it again.

```rust
vcard::own() -> Result<Option<String>>;
vcard::set_own(vcard: &str) -> Result<()>;
vcard::received_count() -> Result<u16>;
vcard::received(index: u16) -> Result<String>;             // the vCard text
vcard::received_display(index: u16) -> Result<String>;     // the name the contact list shows
vcard::received_add(vcard: &str) -> Result<()>;            // at most VCARD_MAX_LEN bytes
vcard::received_update(index: u16, vcard: &str) -> Result<()>;
vcard::received_delete(index: u16) -> Result<()>;
```

Contacts are personal data: change or send one only when the user asked for it.
Example: the vendored plugin `qr_totp` stores a scanned card.

## net: a TCP server (capability `net_listen`)

One listener for all plugins. The firmware accepts the connections and fires the
action while one waits; take it within 5 s.

```rust
net::listen(port: u16, action_id: u32) -> Result<()>;      // Err(Busy): another plugin listens
net::accept() -> Result<Option<TcpStream>>;                // read and write as in socket
net::close(port: u16) -> Result<()>;
```

```rust
// in plugin_on_action(ACT_CLIENT, ..): take every waiting connection
while let Some(client) = net::accept()? {
    let mut request = [0u8; 512];
    let _ = client.read(&mut request, 1000)?;
    client.write(b"HTTP/1.0 200 OK\r\nContent-Length: 3\r\n\r\nhi\n", 1000)?;
}   // closed on drop
```

Clients reach the badge only while WiFi is up (`wifi`). Everyone in the network can
connect: serve nothing private and check every input. Example: the vendored plugin
`webserver`.

## feature: use a function of another plugin

A plugin offers named functions ("print this"), another one calls them.

```rust
feature::feature_available(feature: &str) -> Result<bool>;
feature::use_ext_feature(feature: &str, payload: &[u8], status_action_id: u32) -> Result<()>;
feature::register_provider(feature: &str, action_id: u32) -> Result<()>;
feature::consume_job(max_len: usize) -> Result<Option<Job>>;     // Job { feature, data }
feature::report_result(status: i32) -> Result<()>;               // STATUS_DONE or STATUS_ERROR
```

- **Caller**: `use_ext_feature` brings the provider to the front; `Ok` means accepted,
  not done. The result arrives as `plugin_on_action(status_action_id, _, status)`, but
  only when the caller stays loaded (`background`). Without a provider the firmware
  says so on the screen and the call returns `Err(NotFound)`.
- **Provider**: name the functions in the manifest (`"provides": ["my_feature"]`), call
  `register_provider` for each in `plugin_init`, take the job in the action and
  answer exactly once with `report_result`.

Example: the vendored plugin `thermo_printer` provides `thermo_print`.
