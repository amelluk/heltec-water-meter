# Documentation screenshots

These images show the real firmware dashboard's HTML, CSS and JavaScript served by the local preview fixture with **synthetic sample data**. The banner is hidden for documentation captures; sample-data attribution is provided here and in the project README. They are not measurements from a user's meter or proof of hardware operation.

Run from the repository root:

```sh
node tests/dashboard_preview.cjs --screenshots --no-banner
```

Open `http://127.0.0.1:8765/` and capture these pages using a browser:

| File | Page |
| --- | --- |
| `overview.png` | `/` |
| `consumption.png` | `/water/graphs` |
| `configuration.png` | `/water/config` |
| `export.png` | `/water/export` |

The screenshot mode supplies a selected sample meter, discovery candidates and hourly/daily/monthly graph points. Capture at a 1400 × 1100 CSS-pixel responsive viewport using Chrome DevTools → device toolbar → More options → Capture full size screenshot. The committed PNGs use a 2× pixel ratio. This captures page content without browser chrome, so unrelated tabs, bookmarks and personal network details do not appear. Stop the preview with Ctrl+C when finished.
