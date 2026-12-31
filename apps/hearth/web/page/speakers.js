// How many channels the browser can play here, and which loudspeaker each one is.
import { mark } from "./languages.js";

const KEY = "hearth-player-channels";

// In the order of the channels. It is a WAVE file's, which Hearth sends and Chromium plays. The Web
// Audio standard gives an order up to 5.1 only.
const speakers = {
  2: [mark("Left"), mark("Right")],
  6: [mark("Left"), mark("Right"), mark("Centre"), mark("Subwoofer"), mark("Left surround"), mark("Right surround")],
  8: [
    mark("Left"),
    mark("Right"),
    mark("Centre"),
    mark("Subwoofer"),
    mark("Rear left"),
    mark("Rear right"),
    mark("Side left"),
    mark("Side right"),
  ],
};

// The widths that this output has, the widest first.
export function widths() {
  // sendspin.js plays through a media stream on these, which is stereo.
  const throughStream =
    /iPad|iPhone|iPod/.test(navigator.userAgent) || (navigator.platform === "MacIntel" && navigator.maxTouchPoints > 1);
  let most = 2;
  if (!throughStream) {
    const context = new AudioContext();
    most = context.destination.maxChannelCount;
    void context.close();
  }
  return [8, 6, 2].filter((channels) => channels === 2 || channels <= most);
}

// The width to play: what the person chose, where the output still has it, or the widest.
export function width() {
  const available = widths();
  const wanted = Number(localStorage.getItem(KEY));
  return available.includes(wanted) ? wanted : available[0];
}

export function chooseWidth(channels) {
  localStorage.setItem(KEY, String(channels));
}

// Has `player` ask for PCM of `channels` channels, or of fewer, before it connects. sendspin.js asks
// for stereo only and has no setting for this, so this uses parts of it that are not its interface:
// examine them when the package gets a new version.
export function widen(player, channels) {
  player.core.protocolHandler.advertisedFormats = [8, 6, 2]
    .filter((count) => count <= channels)
    .flatMap((count) =>
      [48000, 44100].map((rate) => ({ codec: "pcm", sample_rate: rate, channels: count, bit_depth: 16 })),
    );
  // An output plays stereo until it is told to use more.
  const output = player.scheduler.audioContext.destination;
  output.channelCount = Math.min(channels, output.maxChannelCount);
}

// Plays a tone from one loudspeaker after the other, and tells `now` the name of each.
export async function test(channels, now) {
  const context = new AudioContext();
  try {
    context.destination.channelCount = Math.min(channels, context.destination.maxChannelCount);
    const merger = context.createChannelMerger(channels);
    merger.connect(context.destination);
    for (const [channel, name] of speakers[channels].entries()) {
      now(name);
      const tone = context.createOscillator();
      const level = context.createGain();
      tone.frequency.value = name === "Subwoofer" ? 60 : 440;
      // In and out in 20 ms: a sudden start or stop is a click.
      const start = context.currentTime + 0.1;
      level.gain.setValueAtTime(0, start);
      level.gain.linearRampToValueAtTime(0.2, start + 0.02);
      level.gain.setValueAtTime(0.2, start + 0.78);
      level.gain.linearRampToValueAtTime(0, start + 0.8);
      tone.connect(level).connect(merger, 0, channel);
      tone.start(start);
      tone.stop(start + 0.8);
      await new Promise((resolve) => (tone.onended = resolve));
    }
  } finally {
    now("");
    await context.close();
  }
}
