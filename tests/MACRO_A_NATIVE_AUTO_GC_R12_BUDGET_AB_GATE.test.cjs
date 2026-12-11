"use strict";
/* R1.2 experimental A/B intentionally not a release gate.
 * Prior runs: at 8MiB both policies succeeded; at (8MiB-1)
 * both policies succeeded with 7 retained ranges; an 8-range
 * replay timed out while rebuilding an isolated compiler.
 * No proven advantage, and no safety regression established.
 * This placeholder must remain SKIP until a reproducible,
 * bounded A/B experiment is available. Do not count as PASS.
 */
const {test}=require("node:test");
test.skip("R1.2 adaptive-threshold A/B inconclusive; no performance claim",()=>{});
