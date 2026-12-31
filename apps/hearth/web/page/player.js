// The player page: a Sendspin player (sendspin.js) that connects to the Hearth that served it. The
// page is plain http, so it can use only what a browser gives a page outside a secure context.
import { choose, chosen, language, languages, text, translate } from "./languages.js";
import { SendspinPlayer } from "./sendspin.js";
import { chooseWidth, test, widen, width, widths } from "./speakers.js";

const NAME_KEY = "hearth-player-name";
const DELAY_KEY = "hearth-player-delay-ms";
const RETRY_MS = 2000;

const element = (id) => document.getElementById(id);
const setup = element("setup");
const playing = element("playing");

let player = null;
let paired = false;
let watch = 0;
let connecting = false;
let retryAt = 0;
let stopped = "";
let nameGiven = "";
let testing = "";

// One browser is one player: its tabs share an identity, and Hearth keeps one connection for each
// identity. So the tab that starts last plays, and the others stop.
const tabs = new BroadcastChannel("hearth-player");
tabs.onmessage = () => stop("This player continues in another tab.");

// Says a sentence, given in English, and only where it is new: a screen reader reads each change.
function show(english, id = "status") {
  const sentence = english && text(english);
  if (element(id).textContent !== sentence) {
    element(id).textContent = sentence;
  }
}

function showState(state) {
  element("volume").value = String(Math.round(state.volume));
  element("muted").checked = state.muted;
  const metadata = state.serverState?.metadata;
  element("title").textContent = metadata?.title ?? "";
  element("artist").textContent = metadata?.artist ?? "";
  element("track").hidden = !metadata?.title;
}

// Connects, and again after each loss. The library's own retries stop when Hearth forgets the
// pairing, and this player must then come back to be paired again.
function connect() {
  const mine = player;
  connecting = true;
  mine
    .connect()
    .catch(() => {})
    .finally(() => {
      if (player === mine) {
        connecting = false;
        retryAt = performance.now() + RETRY_MS;
      }
    });
}

function follow() {
  if (!player.isConnected) {
    paired = false;
    if (!connecting && performance.now() >= retryAt) {
      connect();
    }
  }
  showConnection();
}

function showConnection() {
  if (!player.isConnected) {
    show("No connection to Hearth. This page tries again.");
  } else if (player.isPlaying) {
    show(player.timeSyncInfo.synced ? "Playing." : "Setting the clock.");
  } else if (paired) {
    show("Paired. Select this player in Hearth and start the music.");
  } else {
    show("Connected. Select this player in the network players of Hearth. If it is not paired, pair it.");
  }
}

function start() {
  const name = element("name").value.trim() || defaultName();
  if (name === nameGiven) {
    localStorage.removeItem(NAME_KEY);
  } else {
    localStorage.setItem(NAME_KEY, name);
  }
  const delay = Number(localStorage.getItem(DELAY_KEY)) || 0;
  element("delay").value = String(delay);

  paired = false;
  player = new SendspinPlayer({
    url: `ws://${location.host}/sendspin`,
    clientName: name,
    productName: "Web page",
    manufacturer: "Hearth",
    // The other codecs need WebCodecs, which a plain http page does not have in every browser.
    codecs: ["pcm"],
    syncDelay: delay,
    unpairedAccess: false,
    reconnect: { maxAttempts: 0 },
    onStateChange: showState,
    onDelayCommand: keepDelay,
    onPairing(event) {
      paired = event === "finalized" || (paired && event !== "started");
    },
    onPairingCode(code) {
      element("code").value = code ?? "";
      element("pairing").hidden = !code;
    },
  });
  // First, while the browser still counts this as the user's click.
  const unlocked = player.unlock();
  widen(player, width());
  tabs.postMessage("started");

  element("volume").value = String(player.volume);
  element("muted").checked = player.muted;
  setup.hidden = true;
  playing.hidden = false;
  element("stop").focus();
  show("Connecting to Hearth.");

  const mine = player;
  unlocked
    .catch((error) => console.error("The browser refused the audio output", error))
    .then(() => {
      if (player === mine) {
        connect();
        watch = setInterval(follow, 500);
      }
    });
}

function stop(reason = "") {
  if (!player) {
    return;
  }
  clearInterval(watch);
  const old = player;
  player = null;
  old.destroy(reason ? "another_server" : "user_request");
  element("pairing").hidden = true;
  element("track").hidden = true;
  playing.hidden = true;
  setup.hidden = false;
  stopped = reason;
  show(stopped, "stopped");
  element("stopped").hidden = !reason;
  offerSpeakers();
}

// The output can have changed since the last time.
function offerSpeakers() {
  const available = widths();
  for (const option of element("channels").options) {
    option.disabled = option.hidden = !available.includes(Number(option.value));
  }
  element("channels").value = String(width());
  element("output").hidden = available.length === 1;
}

function keepDelay(delay) {
  localStorage.setItem(DELAY_KEY, String(delay));
  element("delay").value = String(delay);
}

function defaultName() {
  const device = /iPhone|iPad|Android|Windows|Macintosh|CrOS|Linux/.exec(navigator.userAgent)?.[0];
  return text("Web player (%1)", { Macintosh: "Mac", CrOS: "Chromebook" }[device] ?? device ?? text("browser"));
}

function speak() {
  translate();
  element("machine").hidden = language() === "en";
  show(stopped, "stopped");
  show(testing, "speaker");
  if (player) {
    showConnection();
  }
  // A name that the person typed stays.
  const field = element("name");
  if (field.value === nameGiven) {
    field.value = nameGiven = defaultName();
  }
}

for (const [code, name] of Object.entries(languages)) {
  const option = new Option(name, code);
  option.lang = code;
  element("language").add(option);
}
element("language").value = chosen();
element("language").addEventListener("change", (event) => {
  choose(event.target.value);
  speak();
});
speak();
element("name").value = localStorage.getItem(NAME_KEY) ?? nameGiven;
offerSpeakers();
element("channels").addEventListener("change", (event) => chooseWidth(Number(event.target.value)));
element("test").addEventListener("click", async () => {
  element("test").disabled = true;
  try {
    await test(width(), (name) => {
      testing = name;
      show(testing, "speaker");
    });
  } finally {
    element("test").disabled = false;
  }
});
setup.addEventListener("submit", (event) => {
  event.preventDefault();
  element("stopped").hidden = true;
  start();
});
element("stop").addEventListener("click", () => {
  stop();
  element("start").focus();
});
element("volume").addEventListener("input", (event) => player?.setVolume(Number(event.target.value)));
element("muted").addEventListener("change", (event) => player?.setMuted(event.target.checked));
element("delay").addEventListener("change", (event) => {
  const delay = Math.min(5000, Math.max(0, Math.round(Number(event.target.value) || 0)));
  keepDelay(delay);
  player?.setSyncDelay(delay);
});
