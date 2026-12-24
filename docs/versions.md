# Versions of this documentation

This site describes the source on the `main` branch, which can have functions that no release has yet. The documentation of a release does not change after the release.

<ul id="versions"><li><a href="latest/">The newest release</a></li></ul>

The site keeps the eight newest releases, from v0.11.0-beta.1. For an older one, read the `docs/` directory of its [tag](https://github.com/iainchesworthlabs/iclforge/tags).

<script>
  fetch("versions.json").then((response) => response.json()).then((tags) => {
    document.getElementById("versions").replaceChildren(...tags.map((tag, index) => {
      const link = document.createElement("a");
      link.href = tag + "/";
      link.textContent = index === 0 ? tag + " (the newest release)" : tag;
      const item = document.createElement("li");
      item.append(link);
      return item;
    }));
  }).catch(() => {});
</script>
