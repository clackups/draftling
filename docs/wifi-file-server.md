# Web file server

Draftling can serve its documents to a browser on a phone or computer
on the same network: browse folders, read and edit text files, upload,
download (one file or a ZIP of several), rename, move, duplicate and
delete. It is in F1 -> Connectivity -> Web file server (not on the
OnePage Reader, whose ESP32-C61 has too little memory for it):

- **Start on WiFi <network>**: joins the WiFi network Draftling is set
  up for (the one Ctrl+W connects to: `wifi.cfg`, or the network chosen
  last in F1 -> Connectivity -> WiFi) and serves the page there. When no
  network is configured, connect to one in F1 -> Connectivity -> WiFi
  first.
  - **draftling.local** (the row below it): off by default. Turned on,
    Draftling also announces itself as `draftling.local` (mDNS) on
    your WiFi network, and the screen and the QR code use that name
    instead of the IP address, which can change from day to day. Many
    phones cannot open `.local` names (Chrome on Android, or any phone
    with Private DNS switched on): if the QR code does not open the
    page, turn it off again. The IP address is always shown as well.
- **Start an access point "Draftling"**: Draftling makes a WiFi network
  of its own, named `Draftling`, for places without one. Join it from
  the phone or computer with the password below.
- **Password**: the password of the page (and of the access point). It
  is 8 lower-case letters and digits, made up by Draftling the first
  time and kept in its settings.
- **Generate a new password**: replaces it with a new random one, for
  example after showing it to someone who should not keep access.
- **Set your own password...**: type a password of your own instead:
  8 to 63 Latin letters, digits and symbols (spaces only inside it),
  the rules of a WiFi password. Draftling never shows it again: the
  menu and the screen say "user-defined", and the QR codes leave it
  out, so join the access point and log in to the page by typing it.
  "Generate a new password" goes back to a random one.

While the server runs, Draftling shows the address, the password and a
QR code. With a generated password, scan the code with the phone's
camera: it opens the page and logs in, with no password to type. (The
password travels in the part of the address after `#`, which the
browser keeps to itself; the page removes it from the address bar at
once.) With your own password, the code opens the login page and you
type the password there. On a computer, type the address shown
(`http://` and the IP address) and log in with the password. On the
access point `http://draftling.local/` works as well.

With the access point, the QR code first joins the phone to the
`Draftling` WiFi network (the usual WiFi code phone cameras offer to
join), shown left of the text. As soon as the first phone or computer
has joined, the screen goes blank for half a second and then shows
the code that opens the page, this time right of the text. The phone's
network sign-in page (see below) already shows the Draftling files, so
that second code is only needed if you closed the sign-in page. With
a password of your own there is no joining code, and the page's code
only opens the login page.

A phone usually notices that the access point has no internet and
offers to "Sign in to network" (as with a hotel WiFi): tap it, and the
page opens in the sign-in window. After you log in, Draftling answers that
phone's later connectivity checks as if the network had internet, so
the sign-in page does not come back; other phones still get it until
they log in themselves, and logging out brings it back. The phone may
then send all its traffic to the Draftling network, so other apps are
offline while it stays joined. A browser opened from the second QR code may still
time out on a phone that sends everything over mobile data; then use
the sign-in window, choose "Use this network as is" in its menu, or
switch mobile data off while you use the page. The editor is
paused meanwhile: open documents are saved (with unsaved changes it
asks first, unless auto-save is on) and closed first, and the
device stays awake.
Press Esc, Enter or F1 (or tap "Stop server and return") to stop the
server; the page's "Stop server" button stops it too. Either way
Draftling goes back to the Web file server menu.

The page remembers its light or dark appearance in the browser. It
also saves the latest choice on Draftling, so it is restored when using
a captive-portal window that does not retain browser preferences.

## What the page can do

The page lists folders and files, including `git.cfg` and `wifi.cfg`.
`.txt`, `.md`, `.fountain` and `.cfg` files open as plain text, can be
edited, saved and copied to the clipboard; other files are downloaded.
Selected files and folders download as one ZIP file. Uploads go into
the folder shown; a name that already exists can be overwritten,
renamed or skipped (folders are never overwritten). Hidden files and
folders, such as each project's `.git` history, are not shown and
cannot be reached. A file may be at most 4 GB minus 1 byte, if the card
has room.

## Security

- The page always asks for the password. A login lasts until the
  server stops, the browser logs out, or 12 hours without use. After
  three wrong passwords each attempt waits 2 seconds, after ten, a
  minute.
- Only devices on the same local network (the WiFi network's subnet,
  or the access point's) can connect; connections from elsewhere are
  refused.
- The access point is WPA2-protected with the same password.
- Requests that change anything are accepted only from the page
  itself, so another web site open in the same browser cannot use the
  login.
- The connection is plain HTTP, not encrypted beyond what the WiFi
  network itself provides. On a shared network (a cafe, a hotel)
  others on it could read the traffic, including `git.cfg` with its
  access token. Prefer the access point there, and generate a new
  password afterwards if in doubt.
