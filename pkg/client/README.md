# bloody_client

Provide one RemoteSession per backend and keep it alive across socket replacements.
The desktop or CLI calls BackendSession for REST operations. RemoteControl accepts
frames for a specific connection generation and returns owned SessionEvent values.

## Live connection

This example targets a trusted local server. Supply matching HTTP and WebSocket
origins without trailing slashes. For public servers use HTTPS and WSS, provide
http.DnsLookup for hostnames, and leave the insecure and private IP options off.
The pinned Blood HTTP package describes its TLS implementation as pre-alpha.

```blood
let config = http.ClientFetchConfig { allow_http: true, allow_private_ips: true }
provide {
    std.sys.Host, http.LiteralLookup, http.ClientFetch(config),
    bloody.client.LiveTransport("http://127.0.0.1:8188"),
    bloody.client.RemoteSession("desktop-1")
} {
    let stream = bloody.client.dial("ws://127.0.0.1:8188",
        http.WsDialConfig { allow_insecure: true, allow_private_ips: true })?
    defer bloody.client.RemoteSocket.abort(move stream)
    let deadline = http.read_deadline(std.sys.Clock.now(), 5000)
    let event = stream.next_event(deadline)?
    // Dispatch event and keep reading until None or transport failure.
}
```

Use a unique client ID. Process the initial status before submitting work so
the prompt carries the server's session ID. Each dial probes features, opens
the socket, sends fresh client flags and reconciles pending work. Only a
404 or 405 on the read-only API probe selects legacy paths. Jobs always
use /api/jobs. If supplying your own socket, call RemoteControl.connect,
send the returned greeting to its path, then call RemoteControl.reconcile.
Pass the returned generation into receive_text and receive_binary.

## Submission and recovery

Supply a fresh canonical lowercase UUID in PromptRequest.prompt_id. The client
records it before sending a single POST. Use a transport without automatic
retries or redirects. An ambiguous result can mean the server queued the job.
Keep the session and call reconcile to query queue and history. Failed reads
leave unresolved work eligible for another check. Lost means absent from both
successful reads and does not prove that execution never occurred. No state
transition retries a submission. State is in memory for the session lifetime.

MockTransport consumes scripted responses in order. A None entry represents
a lost response after the request was recorded. MockLog.requests exposes the
ordered calls for assertions.
