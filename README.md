# Pothole Reporter
### Road Damage Reporting System

A desktop-style academic project built with **C++17, HTML, CSS, and JavaScript**. The C++ backend runs a local HTTP server; Microsoft Edge displays the interface in an app-style window.

## Team
- Kashaf Naz — F25CSC058
- Eman Fatima — F25CSC103
- Bhavish Kumar — F25CSC063

BSCS, 3rd Semester — Software Engineering  
Salim Habib University, Karachi

## Features
- Citizen registration and sign-in; administrator sign-in.
- Citizens submit road-damage reports with location, description, severity, traffic level, important-location flag, and JPG/PNG photo.
- GPS location and map-point selection; reports with coordinates appear on the map.
- Automatic priority score: severity (1–3) + traffic (1–3) + important-location value (0 or 2). Scores 2–3 = Low, 4–5 = Medium, 6–8 = High.
- Admin dashboard to view reports, filter/search, update status and priority, and delete reports.
- Report statuses: Pending, In Progress, Resolved.
- Citizen report privacy: citizens can view their own reports; admins can view all reports.
- Settings: citizens can update profile and delete their account; both citizens and admins can change their password.
- Light/dark theme, English/Urdu interface labels, and in-app notification preference.
- Local JSON/text-file persistence.

## Requirements
- Windows 10/11
- VS Code
- MSYS2 UCRT64 / MinGW-w64 GCC
- Microsoft Edge
- Internet connection for the Leaflet map and OpenStreetMap tiles

## Build and run
1. Open this **Pothole Reporter** folder in VS Code.
2. Open an MSYS2 UCRT64 terminal in VS Code.
3. Confirm the compiler is available:
   ```bash
   g++ --version
   ```
4. Compile:
   ```bash
   g++ -std=c++17 -O2 src/main.cpp -o PotholeReporter.exe -lws2_32 -lshell32 -lbcrypt
   ```
5. Run:
   ```bash
   ./PotholeReporter.exe
   ```
6. Keep the terminal open while using the app. Press `Ctrl+C` in the terminal to stop the server.

The app runs locally at `http://127.0.0.1:8081`. If Edge does not open automatically, open that address in Edge.


Citizens create their own accounts from **Create an account**. Passwords must be at least 8 characters.

## Project structure
```text
Pothole Reporter/
├── data/                 # Local runtime data (created/updated by the app)
├── src/
│   └── main.cpp          # C++ backend and local HTTP server
├── ui/
│   ├── index.html        # Interface structure
│   ├── style.css         # Interface styling
│   └── app.js            # Frontend behavior
├── .gitignore
└── README.md
```

## Notes and limitations
- This is a local academic prototype, not production security software.
- The server binds to `127.0.0.1`; it is not exposed for public network access.
- The map needs internet access to load Leaflet and OpenStreetMap tiles.
- Language translation covers common interface labels, not every report value or explanatory message.
- Notifications are in-app messages only. Email/password recovery is not configured.
- Admin profile editing and admin account deletion are intentionally unavailable; admin password change is supported.

