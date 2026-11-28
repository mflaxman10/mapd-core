# Metaplan: Catalog page — faceted STAC browser UI

Goal: a beautiful, fast catalog page where a user immediately understands
**what kinds of data exist here and how much of each**, then narrows by
geography, time, and theme to a dataset they can open in Immerse, preview,
or export. Eventually a chat helper turns the same surface conversational —
the page's facet/query state is designed from day one so an assistant can
drive it.

## The core constraint — where this UI can live

Immerse is a **prebuilt webpack bundle** (`frontend/bundle.<hash>.js`) with no
source access in any reachable repo (heavyai org remotes are dead to this
account). We cannot add a page *inside* Immerse.

But we don't need to: `heavy_web_server` serves `e.Static("/*", frontend)`
and all `/stac/*` routes sit behind `middlewares.ProtectRoute` — the same
`immersesid` session cookie. A **standalone catalog app dropped into the
served frontend tree** is same-origin with both the API and Immerse auth:

- Logged-in Immerse users hit it with their existing session → catalog is
  automatically RBAC-scoped (local collections = exactly what they can
  SELECT; fed = registry).
- Unauthenticated → `GET /session/validate` fails → redirect to `/` (Immerse
  login) with a return deep-link; Immerse already lands back on a URL after
  login.
- Served today at `/catalog/index.html` with **zero webserver changes**;
  a dedicated route/`--catalog-ui` flag is a trivial later nicety.

### Home for the source

`webserver/catalog-ui/` in this repo — the page is coupled to the `/stac`
contract it consumes; living beside the API keeps them versioned together.
Build emits a static bundle; deploy = rsync into `frontend/catalog/` on the
target (survives binary swaps — install dirs are `cp -al` copies of the
frontend tree).

## Information architecture

```
┌──────────────────────────────────────────────────────────────┐
│  ◈ Data Catalog        [ search: title, description… ]  ⚙ ⚉ │  ← top bar
├────────────┬─────────────────────────────────────────────────┤
│            │   ┌─ overview map ────────────────────────────┐ │
│  FACETS    │   │  all result footprints, world basemap     │ │
│            │   └───────────────────────────────────────────┘ │
│ Source     │   ┌───────┐ ┌───────┐ ┌───────┐ ┌───────┐      │
│  ● local N │   │ card  │ │ card  │ │ card  │ │ card  │ …    │
│  ○ fed:x N │   └───────┘ └───────┘ └───────┘ └───────┘      │
│            │                                                 │
│ Type       │                                                 │
│  ☐ raster N│                                                 │
│  ☐ vector N│                                                 │
│  ☐ pts/lns │                                                 │
│            │                                                 │
│ Theme      │                                                 │
│  ☐ dem   N │                                                 │
│  ☐ image N │                                                 │
│            │                                                 │
│ Geography  │                                                 │
│  [region ▾]│                                                 │
│  [draw bbox]                                                 │
│            │                                                 │
│ Time       │                                                 │
│  (range /  │                                                 │
│   presets) │                                                 │
└────────────┴─────────────────────────────────────────────────┘
```

Three reads of the same filtered result set — **facet rail** (structure +
counts), **overview map** (geographic structure), **card grid** (the entries
themselves). Any of them can set filters; all stay in sync.

### The collection card — the "elegant and beautiful" centerpiece

Each card is a small atlas entry:

- **Footprint thumbnail** — the collection's bbox drawn as a soft polygon on
  a minimal basemap tile (or, better, a tiny vector canvas: graticule +
  coastline + filled footprint). No live tiles needed — a bundled low-res
  Natural Earth landmass keeps it instant and offline-safe. For fed
  collections with real `thumbnail`/`overview` assets, prefer those.
- **Type glyph + title** — a quiet icon for raster/vector/point/line +
  the human title (fed titles like "Sentinel-2 Level-2A" are already good;
  local table names get title-cased with `_`→space).
- **One-line truth** — region label derived from bbox centroid ("Southern
  California", "Central India"), row count when known, license badge.
- **Provenance chip** — `heavydb` vs `fed:earth-search` (colored dot + label);
  remote cards get the remote's own license/providers.
- **Hover** → footprint lights up on the overview map; **click** → detail
  drawer.

### Facet model — what's actually computable today

| Facet | Source in served JSON | Notes |
|---|---|---|
| Source | `id` prefix / `fed_source` | `local` vs `fed:{id}` — already emitted |
| Data type | item `properties.geo_columns[].type` | POINT/LINESTRING/POLYGON/raster encodings → raster, vector-poly, vector-line, vector-point, mixed |
| Geography | `extent.spatial.bbox` | intersect-test vs picked region/drawn bbox; items via `/stac/search?bbox=` |
| Theme | **needs server help** | see below |
| Time | `extent.temporal.interval` (locals: `[null,null]` today) | meaningful only where populated — mostly fed items' `datetime` |
| Size | **needs server help** | row count exists in `get_geo_catalog` (`MaxRows`) but isn't emitted |
| Free text | title/description substring | client-side, instant |

**Facet counts** are computed client-side over the full collection set —
today ~35, realistic ceiling low thousands; a `/stac/facets` aggregation
endpoint is listed as a phase-gate if catalogs outgrow client compute.

### The theme problem — honest facet substrate (server work, small)

Local collections currently emit no `keywords`/`summaries` — nothing to
facet themes on. Two cheap, honest additions to `collectionJSON`:

1. **`keywords`** — derived, not invented: `raster`/`vector`, the geo SRID
   (`srid:4326`), the DB name for cross-DB entries, table-name tokens
   (split `_`/`-`, dictionary-matched against a theme lexicon: dem, dtm,
   lidar, ortho, imagery, fuels, buildings, parcels, h3, s2, sentinel,
   landsat, naip → theme terms). Fed collections already carry rich remote
   `keywords` (`sentinel/esa`, `DEM/Elevation`, `NAIP/Aerial/USDA`) —
   verified in the harvest cache — but `mergeFedCollections` marshals
   through `models.StacCollection`, which **lacks `keywords`/`summaries`
   fields** and drops them. Add both fields to the struct; remote metadata
   then flows through untouched.
2. **`summaries`** (STAC Collection field made for exactly this) —
   `heavydb:rows` (MaxRows from the geo-catalog RPC), `heavydb:db`,
   `heavydb:cols` count.

The UI then facets Theme on keywords with counts, and can show row-count
badges. No schema invention — both are standard STAC fields.

### Time — honest about coverage

Local tables have no natural datetime (extent `[null,null]`). Fed items
carry real `datetime`s. So the time control is a **range slider + presets**
(last 30d/90d/year/all) that filters fed items via `/stac/search?datetime=`
and simply doesn't exclude no-time locals (shown as "undated" — a facet
group of its own, which is itself informative structure). If we later want
collection-level time for locals, heavydb table created/modified timestamps
are the source — flagged, not committed.

### Geography — three speeds

1. **Region presets** — auto-derived chips from the data itself: cluster
   bbox centroids (the current catalog naturally yields "Southern
   California", "Central India", "Baltimore", "Germany") — computed
   client-side, labeled via a bundled coarse reverse-geocode grid.
2. **Overview-map draw** — drag a bbox on the map; footprints outside fade.
3. **Search items** — bbox passed to `/stac/search` when drilling into
   items, so the same filter flows to the item level.

### Detail drawer (click a card)

Slides in from the right, keeps the grid visible:

- Header: title, provenance, license, extent (formatted bbox + center).
- Tabs: **Items** (paged item list w/ thumbnails + datetimes), **Columns**
  (from item properties — name/type, geo cols highlighted w/ SRID),
  **Query** (asset links — SQL endpoint hint, export affordances, and for
  superusers a "open in Immerse" hand-off).
- Fed items render remote properties verbatim; asset hrefs already rewritten
  proxy-side.

## The chat helper — designed-in, not bolted-on

The page's filter state is a **single serializable query object**:

```ts
{ text?, sources?, types?, themes?, bbox?, datetime?, collection? }
```

An assistant only needs to produce that object. Phase P4:

- `POST /stac/assistant` — thin webserver endpoint: `{q, context?}` → LLM
  (provider config on the server, never in the page) →
  `{summary, query, rationale}`. The endpoint builds its prompt from the
  *live* collection set (cheap: it can fetch `/stac/collections` itself
  server-side) so the model names real collections/themes.
- UI: an "Ask the catalog" box in the top bar → applies returned `query`
  to the facet state, shows `summary` as a dismissible answer card, keeps
  provenance ("assistant filtered to 6 collections").
- Guardrails: the assistant **only** emits a filter query — never data,
  never executes SQL — so there is no injection surface beyond choosing
  filters, and RBAC is untouched (filtering happens against the already-
  authorized collection set).

## Design language

Geospatial-console aesthetic — think Radiant Earth STAC Browser crossed
with Linear's restraint:

- Dark-leaning neutral palette, single accent (electric teal for active
  filters/footprints), warm secondary for fed provenance.
- Type: Inter or system stack; tabular numerals for counts; monospace only
  for IDs/SQL.
- Micro-motion: card hover lift + footprint glow, facet counts animate on
  filter change, drawer slides at ~200ms. Tasteful, off under
  `prefers-reduced-motion`.
- Density toggle (comfortable/compact cards) — catalogs get big.
- Empty/loading/error states designed, not defaulted: skeleton cards,
  "no data matches these filters" with one-click clear, remote-down fed
  cards get a subtle staleness badge (`last_ok:false` is already in the
  registry for superusers; harvest-mode staleness from `harvested_at`).

## Tech choices

- **Build**: small Vite app → static bundle into `frontend/catalog/`.
  Framework: **React + TS** (team familiarity, Immerse-adjacent) or
  Svelte if we want the smallest payload — decide at scaffold; either way
  the bundle must stay under ~300KB gz without the map lib.
- **Map**: MapLibre GL JS + a bundled low-res Natural Earth vector for
  footprints/basemap — no external tile dependency (SSRF-clean, offline
  demos work). deck.gl is overkill for bboxes.
- **State**: URL-search-param-driven filter state (shareable catalog
  views — `?bbox=…&theme=dem`) + a tiny store; no router needed (one page,
  drawer state in URL too: `?col=fed:earth-search:cop-dem-glo-30`).
- **No external fonts/CDN at runtime** — everything bundled (the box may
  be air-gapped or proxied).

## Phases + acceptance bars

Shipped on maraathi (`/catalog/`, webserver `110f113`): **P0** (deployed,
RBAC-verified), **P1** (keywords/summaries live, Theme+Size+Time facets,
GPU preview thumbs — real `render_vega` PNGs, see P5 note), **P2**
(datetime on `/stac/search` verified against fed sentinel items; Items tab
filter-aware + paged), **P3** (fed panel: status chips + refresh/enable/
disable/remove/register, `can_manage` gate, harvest stats surfaced:
`harvested_at`/`collection_count`/`item_count` from the manifest flow
into `/stac/federation` + panel chips), **P5** (density toggle, popstate
sync, a11y pass incl. skiplink/aria/focus-visible, content-visibility
virtualization for >500 cards, `catalog-nav.js` Immerse nav link via the
login-attrs injection seam). Bonus beyond plan: card thumbs are real GPU renders
(`/stac/collections/{id}/preview.png`, disk-cached, point+centroid
families, value-channel quantize), not footprint cartoons.


| Phase | Ships | Acceptance |
|---|---|---|
| **P0 — shell + browse** | `catalog-ui/` scaffold, top bar, card grid w/ footprint thumbs, facet rail (source/type/geo/text) w/ live counts, overview map, detail drawer skeleton, auth redirect, deploy recipe | On maraathi: logged-in user sees ≥35 collections, filters work, admin vs non-super shows different local sets (RBAC visibly honored) |
| **P1 — facet substrate** | server: `keywords`+`summaries`+fed-keyword passthrough on `collectionJSON`; UI: Theme + Size facets, region presets, undated bucket | Theme counts are real (not "1 uncategorized"); fed sentinel/landsat/dem themes flow from remote keywords |
| **P2 — items + time** | drawer Items tab (paged, thumbnails), `/stac/search` wiring for bbox+datetime+collections, time facet | bbox+datetime query against fed:earth-search returns dated sentinel items; undated locals remain browsable |
| **P3 — fed management** | superuser-only admin section: register/PATCH/enable/refresh/harvest-trigger, registry health chips, harvest stats (n items, harvested_at) | register a new fed → appears + harvests; disable → badges + empties merge |
| **P4 — ask the catalog** | `/stac/assistant` endpoint + UI query box + answer card | "show me elevation data in India" → applies theme=dem + bbox → correct subset; assistant can't produce out-of-catalog claims |
| **P5 — polish** | density toggle, share-URL QA, a11y pass, perf (virtualize @>500), app-config.js link into Immerse nav if the rebrand config supports it | lighthouse-clean, keyboard-traversable, share URL round-trips state |

Explicit non-goals for v1: row-level previews of billion-row tables (items
stay dataset-granular), a tile/visualization layer for locals (the `tiles`
asset role stays reserved), editing data from the page.

## Deploy

```bash
cd catalog-ui && npm run build          # emits dist/
rsync -a dist/ maraathi:/data/heavyai/heavyai-install-latest/frontend/catalog/
# live at https://<host>:6273/catalog/index.html
```

The subtree survives `heavy_web_server` swaps (binary lives in `bin/`,
frontend tree untouched) and new install dirs (`cp -al` inherits it).
No webserver rebuild ever required — that's the point of the arrangement.
