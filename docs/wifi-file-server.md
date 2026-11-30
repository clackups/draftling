# Wi-Fi file server

The device can serve its mounted storage to a phone or computer on the
local network. Start it from F1 -> Sync -> "WiFi file server...". The
device screen displays a QR code and the connection addresses. Scan the
code or open `http://draftling.local/`; if local name discovery is not
available, use the IP address shown on the device.

The browser file manager lists folders and files, reads `.txt`, `.md`
and `.fountain` documents as plain text, and copies their text to the
clipboard. It can upload files into the current folder, create folders,
move or duplicate selected items, delete selected items, download one
file, or download selected files and folders as a ZIP archive. Hidden
files and the Wi-Fi and Git configuration files are not exposed.

## Network settings

The server starts in access-point mode by default. Its open network is
named `Draftling`; choose "Existing Wi-Fi network" in the browser's
Settings tab to use the credentials saved in `wifi.cfg` instead. If
joining that network fails, the server falls back to its access point
so the settings page remains reachable. An access-point password is
optional; when set, use the password shown on the device screen.

The service uses unauthenticated HTTP on the local network. Anyone who
can connect to the same network or open access point can manage files
and change the server's network settings. Use it only on a trusted
network; set an access-point password if needed.

While the server is running, the editor and file browser are paused.
Open documents are saved and closed before the server starts, and the
device stays awake until the server is stopped. Select "Stop server and
return" on the device, or press Escape / Enter / F1, to stop the server
and return to the file browser.
