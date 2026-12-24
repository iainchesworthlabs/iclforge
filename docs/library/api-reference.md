# API reference

<a href="../../api/" class="md-button md-button--primary">Open the API reference</a>

The API reference gives each class, function and constant of the installed C++ and C headers. [Doxygen](https://www.doxygen.nl) makes it from the comments in the headers, each time that this site changes. It has its own search.

- To learn how to use the libraries, read [Using the libraries](index.md).
- To find the header for a task, use the [header map](header-map.md).
- To know which headers a `v1.0.0` program can depend on, read [API stability](api-stability.md). The reference also has headers of the Internal and Diagnostic tiers.

It does not have the libraries that we do not install: audio, Sendspin, lyrics, pitch, and the parts of the sinks.

**To make it on your computer**, install Doxygen 1.9.8 or later and run:

```bash
python3 tools/docs/build_api_reference.py --out build/api
```

**The comments.** The headers use usual `//` comments. A comment directly above a declaration, or after it on the same line, is the text of that declaration in the reference. The first comment of a file, with an empty line after it, is the text of the file. `tools/docs/doxygen_comments.py` does this conversion.
