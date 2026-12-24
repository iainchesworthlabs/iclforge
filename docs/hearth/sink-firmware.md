# Sink firmware: install, update, go back

Each tagged release has `hearth_sink` images for five types of board. Thus you can set up and update a board without ESP-IDF. This guide is for a person with a board and a release. It tells you:

- which image a board needs, and how to do a check of a download
- how to install a new board, or a board with an older build
- how to update through the network, what the board does, and how to go back
- what to do when a board does not come back.

To build the firmware, see [An ESP32-S3 sink](sink-esp32-s3.md#build-and-flash). CI makes the images when its `esp` lane runs, which is each night and after some merges to main ([the lane table](../ci-lanes.md#lane-table)). The release workflow adds them to the GitHub release.

!!! note "The images are for development and are not signed"
    Each step checks the images for damage, but the images have no signature. All persons on the network of a
    board can update it, and so can all persons with a USB cable. The project will sign the images when the
    boards are no longer in development. Release `v0.11.0-beta.1` is the first with sink firmware.

## Which image

| Image | For |
|---|---|
| `hearth-sink-esp32s3` | An ESP32-S3 with 16 MB of flash and 8 MB of octal PSRAM, such as the ESP32-S3-DevKitC-1-N16R8 |
| `hearth-sink-esp32c6` | All ESP32-C6 modules. It uses a 4 MB partition table. |
| `hearth-sink-esp32c6-16mb` | An ESP32-C6 with 16 MB of flash |
| `hearth-sink-esp32p4-rev1` | An ESP32-P4 of silicon revision v1.x, such as the DFRobot FireBeetle 2 |
| `hearth-sink-esp32p4-rev3` | An ESP32-P4 of silicon revision v3.x with a 7-inch panel, such as the ESP32-P4X-Function-EV-Board ([An ESP32-P4 sink](sink-esp32-p4.md)) |

A P4 image for one silicon revision does not start on the other, and thus a release has the two. The P4 uses the ESP32-C6 on its board for Wi-Fi. These images do not change the firmware of that C6.

**To find which board you have:**

- **With USB:** `esptool chip-id` shows the chip and its revision, and `esptool flash-id` shows the size of the flash.
- **On the network:** `http://<board>/hardware` shows the chip, the revision and the PSRAM. `http://<board>/firmware` shows the size of the flash and the partition table.

[`ota.py`](#updating-over-the-network) reads the network data and selects the image for each board.

Each image has four files, where `<version>` is the tag of the release:

| File | Function |
|---|---|
| `<image>-<version>.bin` | The app image, for an update through the network |
| `<image>-<version>-factory.bin` | The full flash from address 0, for a new board. It also erases the settings of the board. |
| `<image>-<version>-parts.zip` | The same parts as separate files, with a `flash_args`, for a board that is in use. It keeps the settings. |
| `<image>-<version>-elf.zip` | The ELF file, to read the backtrace or the core dump of a crash |

`hearth-sink-manifest.json` describes the five images for the tools.

## Checking a download

Each release has a `SHA512SUMS` file. In the directory of the download:

```bash
sha512sum --check --ignore-missing SHA512SUMS
```

Each file also has a build provenance attestation. It shows which repository, workflow and commit built the file:

```bash
gh attestation verify hearth-sink-esp32s3-v0.11.0-factory.bin --repo iainchesworthlabs/iclforge
```

If a release has a GPG signature, each file has an `.asc` file, and the release has `iclforge-signing-key.asc`. [Releasing](../releasing.md) tells you about the signatures.

`ota.py push --release` and the [browser installer](sink-installer.md) compare the download with the manifest and `SHA512SUMS` before they write.

## A new board

**In the browser.** [The installer](sink-installer.md) writes the image through USB from Chrome, Edge, or Firefox 151 and later. It then gives the board its network with Improv. Select the option to erase a new board.

**With esptool.** Write the factory image at address 0, from a computer with Python:

```bash
pip install esptool
esptool --port PORT write-flash 0x0 hearth-sink-esp32s3-v0.11.0-factory.bin
```

`PORT` is the serial port of the board, such as `COM5` or `/dev/ttyACM0`. Then give the board its network with Improv ([Join a network](sink-esp32-s3.md#join-a-network)). The name of a new board is `hearth-` and the last six hexadecimal digits of its MAC address.

## A board running an older build

A board with a different build, or one from before the flash layout with two slots, needs one install through USB. The board keeps its name, network and pairings, because these methods do not erase its settings (the NVS partition):

- **In the browser:** use [the installer](sink-installer.md), and do not erase the board.
- **With esptool:** extract the `-parts.zip` of the image. In that directory, run `esptool --port PORT write-flash @flash_args`.

After that, you can update through the network.

## Updating over the network

Each of these methods sends a new app image to a board. The board does a check of the image and restarts with it on trial ([below](#what-the-board-does-during-an-update)).

- **`ota.py`**, in `tools/hearth/` of this repository, is one Python file with nothing to install. It finds the boards, selects the image for each, and compares each download with the manifest and `SHA512SUMS`. Then it waits until each board accepts its image or goes back:

    ```bash
    python ota.py push --release latest --all
    python ota.py push --release v0.11.0 --host hearth-eb2c64.local
    python ota.py status --all
    ```

    `--all` finds the boards with mDNS and needs the Python package `zeroconf`. `--host` gives the address or the `.local` name of one board. The tool updates one board at a time. If a board goes back, the tool stops and does not update the others.

- **The page of the board,** `http://<board>/`: use **Update firmware…** in Firmware, with the `.bin` file of the image. The page reads the start of the file first, and refuses a file for a different chip or project.

- **`hearth`,** the desktop app: use the **Firmware** tab on the settings page of a paired sink.

- **curl:** `curl -T hearth-sink-esp32s3-v0.11.0.bin http://hearth-eb2c64.local/firmware`. This does no checks, but the board does all of its own.

Use the IP address of the board, or its own `.local` name. The board refuses firmware for a different name.

## What the board does during an update

1. **Flash mode.** The board stops the playback, disconnects from its Sendspin server, and accepts no settings. It writes the image into the slot that is not in use. It does a check of the image before it answers.
2. **The trial.** The board restarts with the new image. The image must keep its network address, web server and Sendspin player for 30 seconds. The limit for this is 5 minutes after the start. The board then accepts the image.
3. **The rollback.** If the image fails its trial, panics or resets, the board starts the earlier image and reports why. A power failure during the trial also brings the earlier image back.

`ota.py` shows each step. The result is **updated**, **rolled back** (with the reason) or **did not come back** (with what to do). If an upload stops before its end, the tool sends it one more time. If it fails again, the tool tells the board to leave flash mode and use its current image. The page and `hearth` show the same data.

Each board keeps its recent console output, and the C6 and the P4 also keep the core dump of a crash. You can read them through the network ([README](https://github.com/iainchesworthlabs/iclforge/blob/main/firmware/hearth-sink/README.md)).

## Going back

- **To use the image in the other slot,** select **Roll back** on the page of the board or in `hearth`. You can also run `python ota.py rollback --host <board>`. The board restarts with that image, which then has its own trial.
- **To use an older release,** send it as usual: `python ota.py push --release <tag> --host <board>`.

## When a board does not come back

1. **Set the power of the board to off and on while the new image is on trial.** The board then starts the earlier image. Run `python ota.py status --host <board>` to see its image.
2. **If that does not help, use USB.** Use [the installer](sink-installer.md) without the erase option. As an alternative, use the `-parts.zip` of the release with `esptool write-flash @flash_args`.
3. **If the board does not answer on USB,** set the chip to its download mode. Hold BOOT, press and release RESET, then release BOOT. This mode is in the ROM of the chip, and thus it is always available. After the flash, press RESET one time.
