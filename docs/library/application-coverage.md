# Library capabilities in the applications

The library has more functions than each application. This table shows which application gives you each function. It shows what a user can do, and not each internal call.

--8<-- "docs-snippets/generated/application-capabilities.md"

- The internal audio layer is `iclforge::audio`. The applications in this repository link it, but the development packages do not install it.
- An output policy means that Crucible selects the path for the active device. There is no separate command for it.

For the layouts, rates, metadata fields and coding tools of each codec, refer to [Capabilities and limitations](capabilities.md). [Development status](development-status.md) has the status of each function. [Platforms](../platforms/index.md) has the differences between operating systems and processors.
