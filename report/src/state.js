(function () {
  "use strict";

  const api = window.HvReport = window.HvReport || {};

  api.state = {
    runs: [],
    view: "compare",
    baselineId: "",
    targetId: ""
  };

  api.rowKey = function rowKey(result) {
    // Category + probe name is the stable identity used for native-vs-loaded
    // and unloaded-vs-hooks comparisons.
    return `${result.category}\u0000${result.name}`;
  };

  api.runLabel = function runLabel(run) {
    if (!run) {
      return "";
    }
    return `${run.phase} :: ${run.source}`;
  };

  api.findRun = function findRun(id) {
    return api.state.runs.find((run) => run.id === String(id)) || null;
  };

  api.allRows = function allRows() {
    return api.state.runs.flatMap((run) =>
      run.results.map((result) => ({ run, result }))
    );
  };

  api.pickDefaultRuns = function pickDefaultRuns() {
    /*
     * Prefer a native/unloaded run as baseline and a loaded/hooks run as target.
     * That matches the common workflow while still behaving sensibly if the
     * user drags files in an arbitrary order.
     */
    const runs = api.state.runs;
    if (runs.length === 0) {
      api.state.baselineId = "";
      api.state.targetId = "";
      return;
    }

    const baseline = runs.find((run) => /native|unloaded/i.test(run.phase)) || runs[0];
    const target = runs.find((run) => /loaded|hooks/i.test(run.phase) && run.id !== baseline.id) ||
      runs.find((run) => run.id !== baseline.id) ||
      baseline;

    api.state.baselineId = baseline.id;
    api.state.targetId = target.id;
  };
})();
