**An ESP32 sink closes its connection to the web server when it refuses to play a URL.** The connection stayed open until the next play. The sink now also closes it at the end of each play.
