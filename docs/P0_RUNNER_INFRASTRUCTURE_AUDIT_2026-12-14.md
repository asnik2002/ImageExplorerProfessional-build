# P0 runner infrastructure audit — 2026-12-14
Parent: b59dd8e53aeb26ef49d4a7763d56af7a1d07042c. No product source or primary release workflow changes.
Evidence (UTC, 2026-12-13): IEP runs 282/283 lasted 808/881 s; 284–289 terminated within 3–4 s. Run 289 (49154272579), job 151208036757: windows-2022, runner_id=0, blank runner name/group, zero steps. Logs 404 BlobNotFound, no artifacts; retry of 288 also failed.
Cross-repository controls:
- VacationPlanner private run 49165406409: ubuntu-latest, both jobs runner_id=0.
- FileCopyRegistryProfessional private run 49165064637: windows-latest and ubuntu-latest, all three runner_id=0.
- MyGarden private run 49157865358: ubuntu-latest, both jobs runner_id=0.
- MOEX-StockForecast private run 49157320861: windows-2022 and ubuntu-24.04, all four runner_id=0.
- ImageAndr public run 49156928099: actual Ubuntu runner IDs, build and instrumentation steps succeeded; release-gate step failed separately.
Interpretation: cross-platform, private-repository pre-assignment issue; billing/quota/budget is leading hypothesis, not confirmed. Account billing and Actions permissions endpoints not available through connected API; no billing changes or visibility changes authorized. Owner should inspect run annotations and Billing & licensing usage, budgets, payment history. Minimal two-platform probe starts only on candidate branch changes to its own workflow; no checkout, private source transfer, dependencies or secrets. Probe PASS only demonstrates runner and trivial compiler availability, not product acceptance. Do not expand functionality until full native CI PASS.
