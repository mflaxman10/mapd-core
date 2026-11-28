# Metaplan: STAC data catalogs in HeavyDB + Immerse

Goal: the heavydb stack serves a **Portolan-style STAC catalog** of its own
geospatial data, filtered by the requester's RBAC identity, and lets
authorized users **federate remote STAC APIs/catalogs** so Immerse's catalog
page is a single browse surface for local + remote geodata.

## Non-goals

- Row-level STAC Items over billion-row tables (dataset granularity first;
  row-as-Item via `/search` is a later stretch, gated on pagination work).
- Replacing the existing `--data-catalog` file/link catalog (stays; the STAC
  layer indexes it alongside tables).
- A new auth system — sessions, roles, and privileges stay in heavydb.

## Where the STAC layer lives — decision

Two tiers, deliberately:

| Tier | Home | Job |
|---|---|---|
| STAC HTTP surface | `heavyai/webserver` (Go) — the `heavy_web_server` binary already on :6273 | JSON routes, session cookie → thrift session, federation registry/proxy, response cache |
| Catalog + RBAC truth | `heavydb` (C++) | `get_tables_meta`/`get_table_details`/`get_databases`, geo-column discovery, extent stats, one new thrift RPC if needed |

Rationale: the Go webserver already owns sessions (`immersesid`), already has
`DataCatalog`/`DataCatalogCache`/`DataCatalog404` infrastructure (the
`--data-catalog` flag we just wired on maaruti), and STAC is pure JSON —
Go is the cheap place for it. Putting HTTP+JSON handlers inside heavydb's
C++ HTTP server is possible but ~5× the work and lands a non-core surface in
the query daemon. The one C++ addition worth making is a thrift RPC that
returns **geo-aware table metadata** in one call (see below).

## STAC API surface (Portolan-compatible)

Mounted under `/stac` on `heavy_web_server`:

```
GET /stac/                       landing page + conformsTo
GET /stac/api                  OpenAPI doc (stac-api-spec)
GET /stac/collections          local + federated collections
GET /stac/collections/{id}     collection detail (extent, providers, assets)
GET /stac/collections/{id}/items   dataset items (paged)
GET /stac/search               GET/POST; bbox, datetime, ids, collections
GET /stac/conformance          OGC conformance classes
```

Federation is transparent: remote collections appear under
`/stac/collections/fed:{fed_id}:{collection_id}` with `providers` carrying
the upstream URL — no separate federated endpoint tree.

## heavydb → STAC mapping

| heavydb object | STAC object | Notes |
|---|---|---|
| database (`get_databases`) | nested Catalog | child link off the landing catalog |
| table/view with a `GEOMETRY`/`GEOGRAPHY`/`POINT`/`LINESTRING`/`POLYGON`/`MULTIPOLYGON` col, or raster-encoded col | Collection | extent from column stats where available, else `SELECT ST_Extent(col)` cached with TTL — never a live full-scan per request |
| the dataset itself | Item (one per table, `id = db.table`) | properties = column list + types + row count from `TTableMeta` |
| query/tile/render/export paths | Assets | `rel=data` → thrift/SQL endpoint; `rel=render` → Vega render endpoint; `rel=export` → CSV/GeoJSON/parquet export; `rel=tiles` reserved for the future tile service |
| imported files in `--data-catalog` dir | Items under a `files` collection | the LocalDataCatalog already tracks them |
| FSI foreign tables | Items whose asset hrefs point at the source S3/file | provenance in `providers` |

Geo detection: `TTableDetails`/`TColumnType` already expose type + encoding;
SRID lives on the column type for `GEO*` types. What the thrift API lacks is
a bulk "give me every geo column + extent + row count in one call" — that's
the one new RPC: `get_geo_catalog(session)` returning per-table
`{name, geo_cols[{name,type,srid}], row_count, extent_bbox|null}`. Until it
exists, the webserver can compose it from `get_tables_meta` +
`get_table_details` per table (N calls, cached).

## RBAC model

The catalog **mirrors RBAC, never duplicates it**:

- Every `/stac/*` request resolves `immersesid` → thrift session → `get_session_info` (user + roles).
- Default view = what that session can `SELECT` — enumerate collections by running discovery *as the user*. If `get_tables` already filters by privileges (verify — if not, filter by `has_object_privilege` per object).
- **Full-catalog view**: sessions with a designated grant — reuse `superuser`, or a new catalog privilege/role (`catalog_admin`, `catalog_reader`) if we want finer grain — see the union across all DBs via a service session held by the webserver.
- Remote (federated) collections carry **no local privileges**: any authenticated local user may browse them; registration/management is gated on the federation privilege (below).
- Secrets for remote endpoints live in the keystore, referenced by name — never in the registry row.

## Federation

Registry storage: a table in the system catalog DB
(`heavyai.federated_stac`) — durable, RBAC-protected, survives webserver
restarts, multi-node consistent. (PoC shortcut: JSON file under the
`--data-catalog` dir, migrated later.)

Row: `fed_id, name, root_url, kind{static|api}, auth_ref, owner, created_at,
enabled, mode{proxy|harvest}, ttl_s, last_error`.

Read model — **proxy-on-read first**: on a collections request, fetch the
remote root (timeout + size cap), normalize each child collection into
`fed:{id}:*`, rewrite link hrefs through a local proxy path
(`/stac/proxy/{fed_id}/{remote_path}`) so assets and items resolve.
**Harvest mode** (phase 4): a crawler materializes remote
collections/items into cache tables → enables real cross-catalog `/search`
and render of remote assets.

Write API (catalog-admin role only):

```
POST   /stac/federation          register remote {name, url, kind, auth_ref?, mode?}
GET    /stac/federation          list registered endpoints + health
PATCH  /stac/federation/{id}     enable/disable, rotate auth, change mode
DELETE /stac/federation/{id}
POST   /stac/federation/{id}/refresh   force re-fetch / re-harvest
```

SSRF guard: `https` only by default (config flag for http in dev),
deny-list RFC1918/loopback/link-local unless `--allow-private-federation`,
per-request timeout + byte cap, redirect limit. Registration requires the
federation privilege — a registered URL is an SSRF oracle otherwise.

## Immerse

- Catalog page becomes a **STAC consumer**: same collection list the API
  serves, provenance badge (local vs `fed:x`), extent map preview via the
  existing render machinery.
- Federation management UI (add/pause/remove remote) rendered only when the
  session's roles include the federation privilege.
- Keep the file-upload path — imports land in `--data-catalog` and appear
  under the `files` collection.

## Phases

1. **PoC (webserver only)** — `/stac` landing + collections composed from
   existing thrift calls, session-filtered, extent lazy+TTL cache. No
   federation. Verify with `stac-validator` on the rendered JSON.
   **DONE — live on maraathi; `stac_validator` reports VALID against the
   STAC 1.0.0 collection schema.**
2. **Geo metadata RPC** — `get_geo_catalog` thrift call (C++) for bulk
   extents/geo columns; catalog switches to it. RBAC full-view gate.
   **DONE — deployed on maraathi (`install-render-20261128-geocat`);
   webserver consumes it with a composed-calls fallback on pre-RPC
   binaries. RBAC verified: a non-super session sees only its own DB's
   geo tables (35 → 1), session-DB entries get bare ids, cross-DB get
   `db.table`.**
3. **Federation proxy** — registry table, admin write API, proxy-on-read
   normalization + href rewriting, SSRF guard.
   **MOSTLY DONE — registry (federation.json PoC shortcut), superuser
   POST/GET/PATCH/DELETE + /refresh, proxy-on-read + `fed:{id}:` merge +
   href rewriting, headers-as-auth_ref (masked on read), SSRF: https-only
   default + resolved-IP private deny incl. redirect hops (dev flags:
   `--stac-federation-allow-http`, `--stac-federation-allow-private`).
   Open: durable `heavyai.federated_stac` table.**
4. **Harvest + search + UI** — crawl cache, `/stac/search` across local+fed,
   Immerse catalog page on STAC, federation management UI.
   **PARTIAL — `/stac/search` now merges fed items (bbox + collections
   filtering, provenance props). Open: harvest crawl cache, Immerse
   catalog page, federation management UI.**
5. **Portolan bridge** — export the served tree to a git-backed Portolan
   catalog (`catalog.json` + collections) for `sand-portolan` publishing —
   the same data visible as a static public catalog.
   **DONE — `POST /stac/portolan/export` (superuser) writes
   `data-catalog/portolan/`: catalog.json + `<coll>/collection.json` +
   dataset items, relative doc links, absolute asset hrefs back at the
   live API.**

## Verification

- `stac-validator` + the OGC STAC-API conformance checks on every endpoint.
- RBAC matrix test: users A/B with disjoint grants see disjoint collections;
  admin sees union; anonymous sees nothing (or the public subset only).
- Federation test: second `heavy_web_server` on the box as the remote —
  register it, confirm `fed:*` collections, kill it, confirm cached/
  last-known behavior and `last_error` reporting.
- PoC gate on maaruti: `/stac/collections` renders on :6273 in Immerse's
  catalog page before any C++ work lands.

## Open questions

- Item granularity: dataset-level now; is row-as-Item over `/search` wanted
  for anything (e.g., per-scene browse)? Needs cursor pagination thrift-side.
- Should `/stac` live on the heavydb C++ HTTP port too (self-contained
  installs without the webserver)? Deferred — Go tier first.
- Federated write-back (registering our catalog upstream) — out of scope
  for now.
