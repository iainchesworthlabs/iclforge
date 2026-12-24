# Product pages

The pages at `https://iainchesworthlabs.com/forge/`. They say what the products are and where to get them. The documentation is in
`docs/` and is published separately, on GitHub Pages: link to it, do not repeat it here.

```bash
python3 tools/checks/build_product_pages.py --out build/product-pages/forge
node product-pages/kit/check-palette.mjs --shell product-pages/kit/icl.css build/product-pages/forge/theme.css
```

The first command builds the pages and fails if one of them is wrong: a link with no target, an image with no text, a script, or a file
loaded from another site. It uses the Python standard library only. The second command checks the contrast of the colours, and wants
the directory to have the name of the app.

| Path | Contents |
|---|---|
| `pages/<name>.html` | One page: a header with `title` and `description`, then the contents of `<main>`. `index.html` is `/forge/`; `hearth.html` is `/forge/hearth/`. |
| `theme.css` | The eight colours of the products. |
| `icl-app.json` | The entry for the lists of products on the company site, which reads it when it is deployed. |
| `kit/` | Files copied from `site/assets/v1/` of the `icl-site` repository. Do not edit them here. To update them, copy them again. |

Two kinds of address are replaced when the pages are built. `app:hearth/` becomes a relative link to a page here. `repo:docs/….png`, in
an image, becomes a copy of that file with its width and height, so the pages and the documentation use the same screenshots.

`.github/workflows/product-pages.yml` builds the pages for a pull request and publishes them when a merge to `main` changes them. The
`forge` entry in `infra/lib/apps.ts` of `icl-site` gives this repository the role to do so. Without the four `DOCS_*` secrets the
workflow builds the pages and does not publish them.

`/forge/support/` and `/forge/privacy/` must not move, because other pages and store listings refer to them.
