# Product pages

These are the pages at `https://iainchesworthlabs.com/forge/`. They tell a visitor what the products are and where to get them. The documentation is in `docs/`, and goes to `https://iainchesworthlabs.com/forge/docs/` separately. Link to it, and do not repeat it here.

```bash
python3 tools/checks/build_product_pages.py --out build/product-pages/forge
node product-pages/kit/check-palette.mjs --shell product-pages/kit/icl.css build/product-pages/forge/theme.css
```

The first command builds the pages, with the Python standard library only. It fails if a page has one of these:

- a link without a target
- an image without a text
- a script
- a file from another site.

The second command checks the contrast of the colours. The directory must have the name of the app.

| Path | Contents |
|---|---|
| `pages/<name>.html` | One page: a header with `title` and `description`, then the contents of `<main>`. `index.html` is `/forge/`, and `hearth.html` is `/forge/hearth/`. |
| `theme.css` | The eight colours of the products |
| `icl-app.json` | The entry for the product lists of the company site. That site reads it from the published pages. |
| `kit/` | Copies of files in `site/assets/v1/` of the `icl-site` repository. Do not edit them here. To update them, copy them again. |

The build replaces two types of address:

- `app:hearth/` becomes a relative link to a page here.
- `repo:docs/….png`, in an image, becomes a copy of that file with its width and height. Thus the pages and the documentation use the same screenshots.

`.github/workflows/product-pages.yml` builds the pages for a pull request. When a merge to `main` changes them, it publishes them, and leaves `/forge/docs/` as it is. The `forge` entry in `infra/lib/apps.ts` of `icl-site` gives this repository the role for that. Without the four `DOCS_*` secrets, the workflow builds the pages and does not publish them.

Write the text with the same rules as the documentation (see "Language" in [CONTRIBUTING.md](../CONTRIBUTING.md)).

Never move `/forge/support/` and `/forge/privacy/`, because other pages and store listings refer to them.
