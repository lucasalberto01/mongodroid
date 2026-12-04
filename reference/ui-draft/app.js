// Mongodroid A01 UI - Main entry point
// Modular structure: state, navigation, components, screens
// Currently imports extracted modules, rest of code will be migrated gradually

import { state, W, background, ink, white, paper, launcherBackground, launcherAccent,
         dockHeight, dockY, buttonHeight, fieldLeft, fieldInset, fieldAdvance, glyphHeight,
         keyRowHeight, keyboardTop, left, width, lockLeft, lockHandle, lockTravel, lockY } from './state.js';
import { navigate, goBack, goHome, currentScreen } from './navigation.js';
import { textAt, drawCaret, blinkCaret, MenuBar, DockBar, render, Box, Label } from './components.js';
import { drawCalc, hitCalc, calcKey } from './calc.js';
import { seg7Draw, seg7Measure } from './seg7.js';

// Initialize state from native functions
state.note = typeof noteStorage === "function" ? noteStorage() : "";
state.lastActivity = monotonicMs();

// [REST OF UI.JS CODE - will be migrated to modules gradually]
// For now, this file contains all the remaining code not yet extracted

// Expose navigation functions globally for use in touch handler
globalThis.navigate = navigate;
globalThis.goBack = goBack;
globalThis.goHome = goHome;
globalThis.currentScreen = currentScreen;

// Expose calc functions
globalThis.calcKey = calcKey;
globalThis.drawCalc = drawCalc;
globalThis.hitCalc = hitCalc;

// TODO: Migrate these to separate modules:
// - keyboard.js (keyboard rendering and input)
// - wifi.js (wifi screens)
// - monitor.js (monitor screen)
// - files.js (file manager)
// - notes.js (notes editor)
// - http.js (HTTP client)
// - settings.js (settings screens)
// - home.js (home screen)
// - lock.js (lock screen)
// - touch.js (touch handler with all action logic)
// - draw.js (main draw function)

// Temporary: copy the rest of ui.js here
// [This will be replaced as we migrate more modules]
