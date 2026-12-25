# Install a Hearth sink from the browser

This page writes `hearth_sink` from the newest release to an ESP32-S3, ESP32-C6 or ESP32-P4 board, through its USB cable. You do not have to install software on the computer. The page uses [ESP Web Tools](https://esphome.github.io/esp-web-tools/) and the Web Serial function of the browser.

You need Chrome, Edge, or Firefox 151 or later (May 2026) on a computer. Safari and the browsers on iOS do not have Web Serial.

The site copies the images from each release, because a browser cannot get the files of a release from a different site. The page also asks GitHub if a newer release has firmware, and tells you if one does.

[The sink firmware guide](sink-firmware.md) tells you how to do this with `esptool`, and how to update a board through its network. It also tells you what to do when a board does not come back.

<!-- Raw HTML (md_in_html), so its paths are relative to this page's built URL,
     hearth/sink-installer/ with directory URLs on: "../../assets/" is the site's
     assets. docs.yml fills assets/sink-installer/ when it deploys, with ESP Web
     Tools and the newest release's firmware (tools/hearth/installer_site.py),
     so a local `mkdocs build` shows the page with nothing to install. -->
<script type="module" src="../../assets/sink-installer/esp-web-tools/install-button.js"></script>

<div id="sink-installer" markdown="0">
  <p id="sink-installer-status"><em>Looking for the newest release's firmware…</em></p>
  <p id="sink-installer-newer" hidden></p>
  <div id="sink-installer-boards"></div>
</div>

<script>
// Material for MkDocs reads bare keys as shortcuts, "s", "f" and "/" for its
// search and "n", "p", "." and "," to turn the page, unless a text field has
// the focus. It cannot see a field inside ESP Web Tools' dialog, whose shadow
// roots nest, so a network's name or password typed there lost its letters to
// the search box, or the page. Keys from the dialog stop at the body, after
// the field has had them.
document.body.addEventListener("keydown", (event) => {
  if (event.composedPath().some((node) => (node.localName || "").startsWith("ewt-"))) {
    event.stopPropagation();
  }
});

(async () => {
  const base = "../../assets/sink-installer/";
  // Every chip the firmware is published for, in the order the page shows
  // them. Each is always listed, so a chip with no image says so rather than
  // going missing.
  const chips = ["ESP32-S3", "ESP32-C6", "ESP32-P4"];
  const status = document.getElementById("sink-installer-status");
  const newer = document.getElementById("sink-installer-newer");
  const boards = document.getElementById("sink-installer-boards");
  const link = (href, text) => {
    const a = document.createElement("a");
    a.href = href;
    a.textContent = text;
    return a;
  };
  const day = (stamp) => (stamp || "").slice(0, 10);

  let index = null;
  let problem = "";
  try {
    const response = await fetch(base + "index.json", { cache: "no-store" });
    if (!response.ok) {
      throw new Error(`index.json answered ${response.status}`);
    }
    index = await response.json();
  } catch (error) {
    problem = error.message;
  }
  const images = index && Array.isArray(index.images) ? index.images : [];
  const release = index ? index.tag || index.version || "" : "";

  status.textContent = "";
  if (index === null) {
    status.textContent = "This copy of the site carries no installer firmware (" + problem +
      "). The published site takes it from the newest release that has sink firmware.";
  } else if (images.length === 0) {
    status.textContent = "No release publishes sink firmware yet. Until the first tagged release " +
      "carries it, build the firmware as the board's guide describes or take a recent CI " +
      "esp32-firmware artifact.";
  } else {
    status.append("Firmware from ");
    status.append(index.page ? link(index.page, "release " + release) : release || "the newest release");
    if (index.published) {
      status.append(", published " + day(index.published));
    }
    status.append(". Choose your board:");
  }

  for (const chip of chips) {
    const section = document.createElement("section");
    const heading = document.createElement("h3");
    heading.textContent = chip;
    section.appendChild(heading);
    const mine = images.filter((image) => image.chip === chip);
    if (mine.length === 0) {
      const none = document.createElement("p");
      none.textContent = images.length === 0
        ? "No image yet."
        : (release ? "Release " + release : "This release") + " has no image for the " + chip + ".";
      section.appendChild(none);
    }
    const list = document.createElement("ul");
    list.style.listStyle = "none";
    list.style.marginLeft = "0";
    list.style.paddingLeft = "0";
    for (const image of mine) {
      const item = document.createElement("li");
      item.style.marginLeft = "0";
      const button = document.createElement("esp-web-install-button");
      button.setAttribute("manifest", base + image.manifest);
      const activate = document.createElement("button");
      activate.setAttribute("slot", "activate");
      activate.className = "md-button md-button--primary";
      activate.textContent = "Install on an " + image.title;
      button.appendChild(activate);
      const unsupported = document.createElement("span");
      unsupported.setAttribute("slot", "unsupported");
      unsupported.textContent = "This browser has no Web Serial: use Chrome or Edge, or Firefox 151 or later, on a computer.";
      button.appendChild(unsupported);
      const notAllowed = document.createElement("span");
      notAllowed.setAttribute("slot", "not-allowed");
      notAllowed.textContent = "Web Serial works only on a page served over HTTPS.";
      button.appendChild(notAllowed);
      item.appendChild(button);
      list.appendChild(item);
    }
    if (mine.length > 0) {
      section.appendChild(list);
    }
    boards.appendChild(section);
  }

  // Whether a release newer than the one the site took has firmware: GitHub's
  // API answers other sites, which its release files do not. The page works
  // without this, so a failure here says nothing.
  if (index && index.repository && index.manifest) {
    try {
      const response = await fetch(
        `https://api.github.com/repos/${index.repository}/releases?per_page=30`,
        { headers: { Accept: "application/vnd.github+json" } });
      if (response.ok) {
        const newest = (await response.json()).find((entry) =>
          (entry.assets || []).some((asset) => asset.name === index.manifest));
        if (newest && newest.tag_name !== index.tag) {
          newer.textContent = "";
          newer.append(link(newest.html_url, "Release " + newest.tag_name));
          newer.append(", published " + day(newest.published_at) + ", has newer firmware than " +
            "this page. The site takes it when it is next published, which the release sets " +
            "off. Until then its images are on the release's page, and ");
          newer.append(link("../sink-firmware/", "the sink firmware guide"));
          newer.append(" installs them with esptool.");
          newer.hidden = false;
        }
      }
    } catch (error) {
      // No answer from GitHub: the page offers what it has.
    }
  }
})();
</script>

## Before you start

- **Find which board you have.** [Which image](sink-firmware.md#which-image) lists the five images and tells you how to identify a board. The installer reads the chip before it writes, and refuses an image for a different chip.
- **Connect a USB cable to the serial connector of the board.** On an ESP32-S3 DevKitC-1, this is the connector with the label USB.
- **On a FireBeetle 2 ESP32-P4, use the connector with the label USB 2.0 OTG.** This board has two USB-C connectors and no automatic reset circuit. Set the download mode manually (see [Installing](#installing)). The console is on the other connector ([ESP32-P4](../platforms/bare-metal/esp32-p4.md#reading-the-console)).

## Installing

1. Connect the board, click its button above, and select its port.
2. When the installer asks, erase a new board. Do not erase a board that already has `hearth_sink`.
3. When the installer completes, press RESET one time if you set the download mode manually.
4. Give the board its Wi-Fi network when the installer asks for it. It uses [Improv](https://www.improv-wifi.com/).

If you do not erase a board, it keeps its name, its network and its pairings. It gets the flash layout with two slots, which the updates through the network need.

**If the installer cannot connect,** set the chip to its download mode manually:

1. Hold BOOT.
2. Press and release RESET.
3. Release BOOT, and try again.

This mode is in the ROM of the chip. Thus it operates also on a board whose firmware does not start.

The page of the board is then at `http://hearth-XXXXXX.local/`, where `XXXXXX` is the end of its MAC address. You can install newer releases through the network ([Updating over the network](sink-firmware.md#updating-over-the-network)).

## Third-party notices

The installer is [ESP Web Tools](https://github.com/esphome/esp-web-tools) 10.4.0, from the ESPHome project, with the Apache License 2.0. The site has its own copy, with the licence (`assets/sink-installer/esp-web-tools/LICENSE.txt`), and does not use a CDN.
