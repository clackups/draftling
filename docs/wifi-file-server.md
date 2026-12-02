# Wi-Fi file server

The device can serve its mounted storage to a phone or computer on the
local network. Start it from F1 -> Sync -> "WiFi file server..." and
choose whether to start an access point or connect to a saved Wi-Fi
network. The device screen displays a QR code and the connection
addresses. Scan the code or open `http://draftling.local/`; if local
name discovery is not available, use the IP address shown on the device.

The browser file manager lists folders and files, including `.cfg`
files. It can open, edit and save `.txt`, `.md`, `.fountain` and `.cfg`
files as plain text, and copy their text to the clipboard. It can rename
files, upload files into the current folder, create folders, move or
duplicate selected items, delete selected items, download one file, or
download selected files and folders as a ZIP archive. Hidden files are
not exposed. The selected light or dark appearance is remembered by
the browser for next time. Uploads of 256 KiB or more show a progress
bar and are streamed to the card rather than buffered in memory. A file
may be at most 4 GiB minus 1 byte; available card space and filesystem
limits can reduce that maximum. If an upload or file move conflicts with
an existing file, choose to overwrite it, rename the incoming item, or
cancel. Overwriting is available only when both the moving item and its
destination are files; folders are never overwritten. Cancel stops the
remaining items in a multi-file operation, while already completed
items remain in place.

## Network settings

The access point is named `Draftling` and is open by default. To join
your existing network, choose "Connect to saved Wi-Fi network"; Draftling
uses the credentials saved in `wifi.cfg` or its Wi-Fi settings. If no
network is saved, connect to one from F1 -> Connectivity -> Wi-Fi first.
If the saved network cannot be reached, the server reports the
connection error instead of silently switching modes. Stop it and choose
the access point, or fix the saved network and try again. Starting the
access point disconnects Draftling from any previously connected Wi-Fi
network; it reconnects only when you choose the saved-network mode again.
An access-point password is optional; when set, use the password shown
on the device screen. The browser's Settings tab can also change the
network mode or save an access-point password while the server is
running. Stopping the server turns off its access point. In saved-network
mode, a Wi-Fi connection that was already active before the server
started is kept; a connection started by the server is disconnected.

The service uses unauthenticated HTTP on the local network. Anyone who
can connect to the same network or open access point can manage files
and change the server's network settings. The visible `wifi.cfg` and
`git.cfg` files may contain Wi-Fi passwords or Git access tokens. Use
the server only on a trusted network; set an access-point password if
needed.

While the server is running, the editor and file browser are paused.
Open documents are saved and closed before the server starts, and the
device stays awake until the server is stopped. Select "Stop server and
return" on the device, or press Escape / Enter / F1, to stop the server
and return to the file browser.
