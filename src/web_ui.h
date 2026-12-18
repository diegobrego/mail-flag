#pragma once

// The setup / config web page and its JSON API, on port 80.
// Requests that arrive over the setup hotspot are trusted (its password is only shown on
// the device's own screen). Requests over your home network need the admin password.
void webBegin();
