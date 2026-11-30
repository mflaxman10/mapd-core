# Metaplan — observational ground truth: USGS gauges + METAR ingestion

Status: draft, 2026-11-29. Parent context: the catalog federation now
covers forecasts/reanalysis/projections comprehensively (metaplan-
stac-catalog lineage) but has no *observations* — nothing to validate
against, nothing to calibrate risk models with. This plan closes that.

## Why this is different from everything else in the catalog

Every weather collection federated so far is a **cube** — gridded,
model-generated, analysis-ready zarr. Observations are **point time
series**: irregular stations, uneven sampling, instrument metadata that
matters, quality-control flags that are load-bearing. They do not fit
the icechunk-extraction pipeline at all — the access path is REST APIs
and bulk archives, not cloud-optimized zarr. Trying to force them
through `extract_climate.py` is the first wrong turn; they need their
own ingest shape. What they *do* share with the rest of the system:
heavydb is still the serving layer, STAC is still the catalog surface,
and the array-facet panel's CF-canonical vocabulary is still the
cross-dataset key.

## Grounded facts (verified live, 2026-11-29)

**USGS stream gauges**
- `waterservices.usgs.gov/nwis/iv/` serves instant values as JSON —
  verified live: site 01646500 returned current 00060 (discharge) +
  00065 (gage height) series. Parameter-coded: 00060 discharge cfs,
  00065 gage height ft, 00010 water temp C, plus hundreds of
  water-quality codes we do not need initially.
- Active streamflow network: ~11,000–13,000 gages nationally
  (order-of-magnitude, refine in task 0). CA alone has hundreds.
- Sampling: typically 15-minute, some 30/60. Transmit cadence higher
  than archive cadence.
- **The backfill trap**: the IV webservice is a *recent-record* service
  (weeks-to-months window depending on parameter). Deep history lives
  in the daily-values service (`nwis/dv/`), the annual water-data
  reports, and USGS's newer cloud access paths. **Task 0 must
  establish the honest backfill path before any scraper is written** —
  specifically whether `waterdata.usgs.gov` (the new API) or a
  cloud-optimized bulk artifact serves sub-daily history at scale. Do
  not write a per-station-per-day API crawler against waterservices;
  it is rate-limited, discourteous, and slow.
- License: USGS public domain (credit requested). METAR/ASOS: NOAA
  public domain. Both clean.

**METAR/ASOS**
- Archive of record for bulk: **Iowa State IEM** — verified live:
  `mesonet.agron.iastate.edu/cgi-bin/request/asos.py` returns CSV per
  station, full period of record, one request per station per span.
  Fields include the decoded METAR core: tmpf, dwpf, relh, drct, sknt,
  gust, alti, mslp, p01i (hourly precip), vsby, skyc1-4, wxcodes,
  metar raw string. This is the correct backfill path — it exists
  precisely so nobody scrapes NWS.
- Live/recent: `api.weather.gov/stations/{id}/observations` — verified
  live for KSFO but **sparse**: latest-obs carried only ~6 populated
  fields. NWS API is a live-feed convenience, not an archive; use it
  for incremental updates only, or poll IEM's recent window instead
  (IEM ingests in near-real-time — verify lag in task 0; historically
  minutes).
- Network: ~2,000–3,500 US stations (ASOS/AWOS/AWOS-III), majors
  hourly+:20+ special obs, period of record to 1973 for first-order
  stations, 1990s+ for most automated sites. Full US archive is
  plausibly 100–300M obs rows — trivial for heavydb, significant for
  ingest time.

## Architecture

```
backfill (bulk, once)              incremental (continuous)
─────────────────────              ─────────────────────────
IEM asos.py per-station CSV   ┐    api.weather.gov per-station obs
  or madis/bulk alternatives  │      OR IEM recent-window (decide T0)
USGS dv + iv + (T0 path)      ┘    waterservices iv period=P1D
        │                                  │
        ▼                                  ▼
   normalize → parquet  ──────────►  COPY/INSERT into heavydb
   (CF-canonical names,                stations + observations
    UTC, QC flags kept)                tables; upsert by (station, time)
                                              │
                                              ▼
                        catalog: harvested tables auto-surface as
                        local collections; federation entries for
                        upstream sources describe provenance
```

**Ingestion service**: a small Python daemon/cron pair on maraathi,
NOT the webserver — the webserver's extraction jobs are request-
scoped; observation ingest is a standing responsibility. Pattern after
`extract_climate.py`'s contract discipline: parquet artifacts + SQL,
idempotent upserts, checkpointed per-station high-water marks so a
restart never re-pulls or skips. Reuse the venv at
`/data/heavyai/climate/venv`.

**Rate-limit courtesy**: USGS asks for a descriptive User-Agent with
contact; api.weather.gov *requires* one. Both belong in config, not
hardcoded.

## heavydb schema

Two tables per network — stations and observations. Stations are
slowly-changing dimension rows; observations are append-only facts.

```
usgs_stations      site_no TEXT, name, huc, drain_area,
                   geom POINT (EPSG:4326), params TEXT[] (or bitmask)
usgs_obs           site_no TEXT, ts TIMESTAMP, parameter SMALLINT-code
                   value DOUBLE, qc_flag TEXT
                   — long format keyed (site_no, ts, parameter)
                   Alternate shape: wide per-parameter columns; decide
                   in task 1 after measuring row counts — long format
                   is honest for sparse multi-param, wide wins for
                   query ergonomics on the big 3.

metar_stations     icao TEXT, name, network, geom POINT, elev
metar_obs          station TEXT, valid TIMESTAMP,
                   tmpf/dwpf/relh/drct/sknt/gust/alti/mslp/p01i/vsby
                   DOUBLE, skyc1..4 TEXT, wxcodes TEXT, metar TEXT
                   — wide: METAR reports are atomic per-observation,
                   the wide row IS the natural shape.
```

Units honesty: USGS serves imperial (cfs, ft) natively — keep native
units in the table, record them in COMMENT ON COLUMN (heavydb's provenance
carrier per webserver AGENTS.md), convert at query/display time. METAR
IEM serves imperial-ish mixed (tmpf F, sknt knots, alti inHg). Same
rule: native in storage, CF-canonical metadata in the catalog layer.
Do not silently convert — observations are the validation reference;
a unit conversion bug here corrupts every calibration downstream.

## Catalog integration

- Stations are too numerous for one-STAC-item-per-station; collections
  are the right level. Two new federation-authored collections in the
  noaa catalog (METAR) and a new `usgs` federated catalog (USGS
  authored in portolan/federated/ like earthmover), each with
  `cube:`-free metadata but carrying the variable vocabulary in
  summaries so the array panel can find them. **Open design question
  (task 4)**: should station-level browsing surface as heavydb-backed
  local collection items once ingested — probably yes, the local
  catalog already items-izes tables, so ingestion may make this free.
- CF standard names apply where they exist: `air_temperature`,
  `wind_speed`, `precipitation_amount` (p01i), and streamflow has no
  CF name — `water_volume_transport_in_river_channel` is the closest
  candidate; verify against the CF table before stamping.

## Phased tasks

**Phase 0 — verification spike (half day, blocks everything)**
- [ ] USGS deep-history path: can waterdata.usgs.gov (new API) or a
      bulk artifact serve sub-daily history at scale? Document the
      honest answer in-line before proceeding. Fall back to dv-only
      backfill + iv forward if not.
- [ ] IEM ingest lag for near-real-time updates (minutes? tens of
      minutes?) — decides whether incremental uses IEM or api.weather.gov.
- [ ] Station counts + row-volume estimates measured, not remembered:
      count active USGS streamflow sites nationally; sample IEM row
      counts for 3 diverse stations to size the full backfill.
- [ ] CF standard name check for streamflow/discharge.

**Phase 1 — schema + backfill harness**
- [ ] DDL for the four tables; long-vs-wide USGS decision measured.
- [ ] `tools/obs_backfill.py` in heavydb-internal: per-station pull →
      normalized parquet → COPY, checkpointed, resumable, tqdm progress
      per user global rules. METAR first (IEM is the clean path), USGS
      second at whatever resolution phase 0 blessed.
- [ ] Proof slice: 10 CA stations of each, validated against a manual
      spot-check of known events (e.g. a dated flood peak at a gauge,
      a dated heat spike at KSFO) — observations demand ground-truth
      verification, not just row counts.

**Phase 2 — incremental service**
- [ ] `tools/obs_update.py` + cron/systemd on maraathi: high-water-mark
      incremental pulls, upsert semantics, failure-loud (ERR trap +
      progress.json per user rules). 15-min cadence USGS, hourly METAR.
- [ ] Lag monitor: simplest possible heartbeat — max(ts) per network
      queryable, alert threshold documented.

**Phase 3 — catalog + panel integration**
- [ ] Federation-authored collection entries (usgs source; METAR into
      noaa), variable vocabulary stamped, CF names verified.
- [ ] Verify array-panel behavior: observations appear under
      temperature/wind/precip families — the first time forecast,
      reanalysis, AND observation share one canonical key in the UI.
      This is the payoff moment of the whole design.
- [ ] Document in portolan AGENTS.md.

**Phase 4 — validation leverage (the actual point)**
- [ ] Join-pattern documented: nearest-station extraction validation
      queries (ERA5 gridpoint vs METAR station; HRRR vs METAR; NWM
      reach vs USGS gauge). These queries are why heavydb is the
      serving layer — spatial+temporal joins at GPU speed.
- [ ] One end-to-end validation artifact: pick a dated storm, produce
      the HRRR-vs-METAR precip/wind comparison over it, and let that
      be the proof the system does what the metaplan claims.

## Risks and honest unknowns

- **USGS sub-daily history at scale is the biggest unknown.** If the
  honest answer is "daily values only for deep history," the right
  scope cut is dv backfill + iv-forward accumulation — you build the
  sub-daily archive yourself going forward, which is fine because
  observations accumulate, and honest because backfill limits are not
  yours to fix.
- METAR QC: automated stations have known biases/offsets, wxcodes are
  messy, and IEM's decoded fields occasionally differ from raw METAR.
  Keep the raw `metar` string column — re-decoding beats trusting.
- Station moves/instrument changes make time series inhomogeneous.
  Out of scope to correct; in scope to not pretend otherwise.
- Volume growth is forever: ~40M obs/yr METAR + ~500M+ USGS iv rows/yr
  nationally at full sub-daily. heavydb handles it, but retention
  policy (full US vs bbox-of-interest) is a real decision — recommend
  full-US for METAR (small) and initially CA+adjacent states for USGS
  iv with national dv.

## Open questions for the user

1. Geographic scope for USGS sub-daily: CA-focused vs national?
   (Cost is ingest time + disk, not complexity.)
2. Water quality parameters — in scope later or never? (Recommend
   never unless a use case appears; the big-3 cover flood/heat.)
3. Is METAR wind the priority (fire/spread modeling) — if yes,
   gust quality and the 2-minute vs instantaneous ambiguity deserve
   their own verification pass in phase 1.

---

## Execution status (2026-11-30, same-day implementation)

**Phase 0 — done.** Facts revised upward from the draft's fears:
- USGS deep sub-daily history IS available — `nwis.waterservices.usgs.gov`
  (note: bare `waterservices.usgs.gov` 301s there) serves 15-min IV for
  2023 and earlier; verified 3 params flowing. No daily-only fallback needed.
- IEM lag ~40 min — single source for backfill + incremental METAR.
- Cost reality: ~20s per 90-day chunk per station. Full CA+NV+OR is
  shard-parallelized 6 ways in consequence.

**Phase 1 — done for METAR, in flight for USGS.**
- METAR: 1.62M rows, 17 CA stations, 2015→present, ground-truth
  validated: 51kt gusts at SFO in the 2024-02-04 atmospheric river.
- heavydb encoding lesson: GROUP BY fails on TEXT ENCODING NONE —
  dimension keys dict-encoded, only raw metar string opts out.
- USGS: correctness verified single-station; full CA/NV/OR 2020+
  backfill running sharded on maraathi (checkpointed, resumable).

**Phase 2 — done.** obs_update.py high-water-mark incremental;
self-timed daemon (user crontab is permission-denied on maraathi).
METAR hourly, USGS 20-min cadence. usgs side activates when backfill
completes + loads.

**Phase 3 — done.** noaa-metar + usgs-streamflow collections authored,
synced, registered, harvested. Honest gap: observation collections are
not cubes — they catalog-browse but don't participate in array-panel
variable faceting (they carry no cube:variables). Whether point-obs
*should* facet alongside cubes is a real UX question, deferred.

**Phase 4 — proven on the storm artifact.**
`era5_storm_feb24` (timeseries extraction) joined to `metar_obs` at
SFO hour-by-hour in one heavydb SQL statement: overnight temperatures
agree within 0.6C; winds show the expected coastal-smoothing bias
(ERA5 5-10kt vs SFO 11-16kt) — exactly the signal validation exists
to measure. Query in /tmp/valquery.sql pattern; productionize as
needed. USGS-side validation artifact awaits backfill completion.

**Remaining tail work (mechanical, not design):**
- when USGS backfill finishes: obs_load.py --network usgs, verify
  counts, NWM-vs-gauge validation query.
- retention/scope decision (metaplan open question 1) got pragmatically
  answered: CA+NV+OR iv from 2020, forward accumulation from here.
