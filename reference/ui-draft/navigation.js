import { state } from './state.js';

// Stack-based navigation
const navigationStack = [];

export function setScreen(name) {
  state.screen = name;
}

export function currentScreen() {
  return state.screen;
}

export function navigate(name) {
  if (state.screen) navigationStack.push(state.screen);
  state.screen = name;
}

export function goBack() {
  if (navigationStack.length > 0) {
    state.screen = navigationStack.pop();
    return true;
  }
  return false;
}

export function goHome() {
  navigationStack.length = 0;
  state.screen = "main";
}

export function getStack() {
  return navigationStack;
}
