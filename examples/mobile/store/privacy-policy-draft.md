# Privacy policy — DRAFT for NOD3 Sensor (Blocco E)

Status: draft prepared in the repo. It is NOT hosted anywhere
and NOT in effect. Before any store submission the owner must
review it, publish it at a public URL under their control, and
put that URL in the Play Console listing (docs/android-store.md).

NOD3 Sensor (package tv.iphox.nod3sensor) does not collect,
store on any server, or share personal data. It has no account
system, no analytics, no advertising and no third-party SDKs.

Data kept on the device only, in the app-private storage: a run
counter with the last alarm threshold and checksum, and glue
counters (touches, launches, pauses, network probes, audio
plays, exports, sensor events). Uninstalling the app removes
them. Pressing the E key writes a text report with the same
counters to the app-specific external storage directory, where
the user can read or delete it.

Network: the app declares the INTERNET permission for one
explicit, user-triggered probe (double tap or Enter key): a
single TCP connection and HTTP HEAD request to example.com:80.
No user data is sent; the request contains only the HTTP method
and Host header. Nothing is transmitted at startup or in the
background.

Sensors: the accelerometer is read locally to display smoothed
values on screen. Sensor readings are not stored (only a count
of events) and never leave the device.

Contact: to be filled in by the owner before publication.
