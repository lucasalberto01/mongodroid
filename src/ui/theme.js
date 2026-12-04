// Framebuffer colors use 0xRRGGBB. Add a screen key to override the default.
const theme = {
  backgrounds: {
    default: 0xf4f4f0,
    main: 0x182336,
    lock: 0x111111,
    // settings: 0xe6f0ff,
    // files: 0xfff0db,
  },
  systemBar: 0x182336,
};

function screenBackground(name) {
  return theme.backgrounds[name] ?? theme.backgrounds.default;
}
