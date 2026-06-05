(function () {
  "use strict";

  const api = window.HvReport = window.HvReport || {};

  function escapeHtml(value) {
    return String(value ?? "")
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function formatNumber(value) {
    const number = Number(value);
    if (!Number.isFinite(number)) {
      return "";
    }
    if (Math.abs(number) >= 1000000) {
      return number.toExponential(3);
    }
    if (Math.abs(number) >= 1000) {
      return number.toFixed(0);
    }
    if (Math.abs(number) >= 10) {
      return number.toFixed(2);
    }
    return number.toFixed(3);
  }

  function badge(text, kind) {
    return `<span class="badge ${kind || "ok"}">${escapeHtml(text)}</span>`;
  }

  function phaseChip(phase) {
    return `<span class="phase-chip">${escapeHtml(phase)}</span>`;
  }

  function metric(label, value, detail, kind) {
    return `
      <div class="metric ${kind || ""}">
        <div class="label">${escapeHtml(label)}</div>
        <div class="value">${escapeHtml(value)}</div>
        <p>${escapeHtml(detail)}</p>
      </div>`;
  }

  function statValue(result, metricName) {
    if (!result || !result.stats) {
      return null;
    }
    const value = Number(result.stats[metricName]);
    return Number.isFinite(value) ? value : null;
  }

  function resultValue(result, metricName) {
    const stat = statValue(result, metricName);
    if (stat !== null) {
      return formatNumber(stat);
    }
    if (!result) {
      return "";
    }
    if (Object.prototype.hasOwnProperty.call(result, "detected")) {
      return result.detected ? "detected" : "clean";
    }
    return result.value || result.status || "";
  }

  function compareRows(baseline, target, metricName, diffMode) {
    /*
     * Compare on stable row keys, not array order. New probes can appear in one
     * run without shifting every later row into a false positive diff.
     */
    if (!baseline || !target) {
      return [];
    }

    const baselineMap = new Map(baseline.results.map((result) => [api.rowKey(result), result]));
    const targetMap = new Map(target.results.map((result) => [api.rowKey(result), result]));
    const keys = [...new Set([...baselineMap.keys(), ...targetMap.keys()])].sort();

    return keys.map((key) => {
      const left = baselineMap.get(key) || null;
      const right = targetMap.get(key) || null;
      const sample = right || left;
      const leftStat = statValue(left, metricName);
      const rightStat = statValue(right, metricName);
      const hasStats = leftStat !== null || rightStat !== null;
      const ratio = leftStat > 0 && rightStat !== null ? rightStat / leftStat : null;
      const delta = leftStat !== null && rightStat !== null ? rightStat - leftStat : null;
      const detectionFlip = Boolean(left && right &&
        Object.prototype.hasOwnProperty.call(left, "detected") &&
        Object.prototype.hasOwnProperty.call(right, "detected") &&
        left.detected !== right.detected);
      const valueChanged = resultValue(left, metricName) !== resultValue(right, metricName) ||
        (left && right && left.status !== right.status) ||
        !left || !right;
      // A row is "changed" if its verdict flips, value/status differs, it is
      // missing on one side, or the selected timing metric moves.
      const changed = detectionFlip || valueChanged || (ratio !== null && ratio !== 1);

      return {
        category: sample.category,
        name: sample.name,
        left,
        right,
        hasStats,
        ratio,
        delta,
        detectionFlip,
        changed
      };
    }).filter((row) => {
      if (diffMode === "changed") {
        return row.changed;
      }
      if (diffMode === "detections") {
        return row.detectionFlip;
      }
      if (diffMode === "timing") {
        return row.hasStats;
      }
      return true;
    });
  }

  function filteredRows(els) {
    const query = els.searchBox.value.trim().toLowerCase();
    const category = els.categoryFilter.value;
    return api.allRows().filter(({ run, result }) => {
      if (category && result.category !== category) {
        return false;
      }
      if (!query) {
        return true;
      }
      return [run.phase, run.source, result.category, result.name, result.status, result.value, result.detail]
        .join(" ")
        .toLowerCase()
        .includes(query);
    });
  }

  function renderSummary(els) {
    const rows = api.allRows();
    const detections = rows.filter(({ result }) => result.detected === true).length;
    const timing = rows.filter(({ result }) => result.stats).length;
    const changed = compareRows(api.findRun(api.state.baselineId), api.findRun(api.state.targetId), els.metricSelect.value, "changed").length;

    els.summary.innerHTML = [
      metric("Runs", api.state.runs.length, api.state.runs.map((run) => run.phase).join(", ") || "none"),
      metric("Results", rows.length, `${timing} timing rows`),
      metric("Detections", detections, detections ? "review flips and flags" : "none flagged"),
      metric("Diff Rows", changed, "changed baseline vs target"),
      metric("Phantom", rows.filter(({ result }) => result.category === "phantom").length, "driver telemetry rows"),
      metric("Kernel", rows.filter(({ result }) => result.category === "kernel-probe").length, "probe snapshots")
    ].join("");
  }

  function renderRunSelectors(els) {
    const options = api.state.runs.map((run) =>
      `<option value="${escapeHtml(run.id)}">${escapeHtml(api.runLabel(run))}</option>`
    ).join("");
    els.baselineSelect.innerHTML = options || `<option value="">No runs loaded</option>`;
    els.targetSelect.innerHTML = options || `<option value="">No runs loaded</option>`;
    els.baselineSelect.value = api.state.baselineId;
    els.targetSelect.value = api.state.targetId;
  }

  function renderCategoryFilter(els) {
    const current = els.categoryFilter.value;
    const categories = [...new Set(api.allRows().map(({ result }) => result.category))].sort();
    els.categoryFilter.innerHTML = `<option value="">All categories</option>` +
      categories.map((cat) => `<option value="${escapeHtml(cat)}">${escapeHtml(cat)}</option>`).join("");
    if (categories.includes(current)) {
      els.categoryFilter.value = current;
    }
  }

  function renderCompareSummary(els) {
    const baseline = api.findRun(api.state.baselineId);
    const target = api.findRun(api.state.targetId);
    if (!baseline || !target) {
      els.compareSummary.innerHTML = metric("Awaiting Input", "0", "load at least two files");
      return;
    }

    const all = compareRows(baseline, target, els.metricSelect.value, "all");
    const changed = all.filter((row) => row.changed);
    const flips = all.filter((row) => row.detectionFlip);
    const timing = all.filter((row) => row.hasStats);
    const slower = timing.filter((row) => row.ratio !== null && row.ratio >= Number(els.warnRatio.value || 1.25));

    els.compareSummary.innerHTML = [
      metric("Baseline", baseline.phase, baseline.source),
      metric("Target", target.phase, target.source),
      metric("Changed", changed.length, "rows with status/value/timing deltas"),
      metric("Detection Flips", flips.length, "detected state changed"),
      metric("Timing Rows", timing.length, "matched or new timing probes"),
      metric("Slow Ratios", slower.length, `>= ${els.warnRatio.value}x baseline`)
    ].join("");
  }

  function table(headers, rowsHtml) {
    return `
      <div class="table-wrap">
        <table>
          <thead><tr>${headers.map((h) => `<th>${escapeHtml(h)}</th>`).join("")}</tr></thead>
          <tbody>${rowsHtml}</tbody>
        </table>
      </div>`;
  }

  function renderCompare(els) {
    const baseline = api.findRun(api.state.baselineId);
    const target = api.findRun(api.state.targetId);
    if (!baseline || !target) {
      els.view.innerHTML = `<div class="empty">Load result files to compare unloaded/native against loaded/hooks.</div>`;
      return;
    }

    const query = els.searchBox.value.trim().toLowerCase();
    const category = els.categoryFilter.value;
    const rows = compareRows(baseline, target, els.metricSelect.value, els.diffMode.value)
      .filter((row) => (!category || row.category === category) &&
        (!query || `${row.category} ${row.name} ${resultValue(row.left, els.metricSelect.value)} ${resultValue(row.right, els.metricSelect.value)}`.toLowerCase().includes(query)));

    if (rows.length === 0) {
      els.view.innerHTML = `<div class="empty">No comparison rows match the current filters.</div>`;
      return;
    }

    const warnRatio = Number(els.warnRatio.value) || 1.25;
    els.view.innerHTML = table(["Category", "Test", "Baseline", "Target", "Delta", "Ratio", "Signal"], rows.map((row) => {
      const ratioKind = row.detectionFlip || (row.ratio !== null && row.ratio >= warnRatio) ? "bad" :
        row.changed ? "warn" : "ok";
      const trClass = ratioKind === "bad" ? "diff-hot" : ratioKind === "warn" ? "diff-warn" : "";
      return `
        <tr class="${trClass}">
          <td>${escapeHtml(row.category)}</td>
          <td><div class="mono">${escapeHtml(row.name)}</div><div class="muted">${escapeHtml((row.right || row.left).detail || "")}</div></td>
          <td class="mono">${escapeHtml(resultValue(row.left, els.metricSelect.value))}</td>
          <td class="mono">${escapeHtml(resultValue(row.right, els.metricSelect.value))}</td>
          <td class="mono">${row.delta === null ? "" : formatNumber(row.delta)}</td>
          <td>${row.ratio === null ? `<span class="muted">n/a</span>` : badge(`${formatNumber(row.ratio)}x`, ratioKind)}</td>
          <td>${badge(row.detectionFlip ? "flip" : row.changed ? "changed" : "same", ratioKind)}</td>
        </tr>`;
    }).join(""));
  }

  function renderTiming(els) {
    /*
     * Timing view builds a lightweight baseline map from native/unloaded runs.
     * This highlights loaded or hook-lab slowdowns without requiring the user
     * to manually pair every individual row.
     */
    const metricName = els.metricSelect.value;
    const rows = filteredRows(els).filter(({ result }) => result.stats);
    if (rows.length === 0) {
      els.view.innerHTML = `<div class="empty">No timing rows match the current filters.</div>`;
      return;
    }

    const warnRatio = Number(els.warnRatio.value) || 1.25;
    const maxValue = Math.max(...rows.map(({ result }) => Number(result.stats[metricName]) || 0), 1);
    const baseline = new Map();
    for (const { run, result } of rows) {
      if (/native|unloaded/i.test(run.phase)) {
        baseline.set(result.name, Number(result.stats[metricName]) || 0);
      }
    }

    els.view.innerHTML = table(["Phase", "Test", metricName.toUpperCase(), "Vs Baseline", "Distribution", "Source"], rows.map(({ run, result }) => {
      const value = Number(result.stats[metricName]) || 0;
      const base = baseline.get(result.name);
      const ratio = base > 0 ? value / base : null;
      const ratioKind = ratio === null ? "ok" : ratio >= warnRatio ? "bad" : ratio >= 1.10 ? "warn" : "ok";
      const pct = Math.min(100, (value / maxValue) * 100);
      return `
        <tr>
          <td>${phaseChip(run.phase)}</td>
          <td><div class="mono">${escapeHtml(result.name)}</div><div class="muted">${escapeHtml(result.detail || "")}</div></td>
          <td class="mono">${formatNumber(value)}</td>
          <td>${ratio === null ? `<span class="muted">no baseline</span>` : badge(`${formatNumber(ratio)}x`, ratioKind)}</td>
          <td class="bar-cell">
            <div class="mono">min ${formatNumber(result.stats.min)} / p50 ${formatNumber(result.stats.p50)} / p95 ${formatNumber(result.stats.p95)} / p99 ${formatNumber(result.stats.p99)} / max ${formatNumber(result.stats.max)}</div>
            <div class="bar"><span class="${ratioKind}" style="width:${pct}%"></span></div>
          </td>
          <td>${escapeHtml(run.source)}</td>
        </tr>`;
    }).join(""));
  }

  function renderGeneric(els, category, emptyText) {
    const rows = filteredRows(els).filter(({ result }) => !category || result.category === category);
    if (rows.length === 0) {
      els.view.innerHTML = `<div class="empty">${escapeHtml(emptyText)}</div>`;
      return;
    }

    els.view.innerHTML = table(["Phase", "Category", "Name", "Status", "Detection", "Value", "Detail", "Source"], rows.map(({ run, result }) => {
      const detection = Object.prototype.hasOwnProperty.call(result, "detected")
        ? badge(result.detected ? "yes" : "no", result.detected ? "bad" : "ok")
        : "";
      return `
        <tr>
          <td>${phaseChip(run.phase)}</td>
          <td>${escapeHtml(result.category)}</td>
          <td class="mono">${escapeHtml(result.name)}</td>
          <td>${badge(result.status, result.status === "ok" ? "ok" : result.status === "skipped" ? "warn" : "bad")}</td>
          <td>${detection}</td>
          <td class="mono">${escapeHtml(result.value || "")}</td>
          <td>${escapeHtml(result.detail || "")}</td>
          <td>${escapeHtml(run.source)}</td>
        </tr>`;
    }).join(""));
  }

  function renderDetections(els) {
    const rows = filteredRows(els).filter(({ result }) =>
      Object.prototype.hasOwnProperty.call(result, "detected")
    );
    if (rows.length === 0) {
      els.view.innerHTML = `<div class="empty">No detection rows match the current filters.</div>`;
      return;
    }

    els.view.innerHTML = table(["Phase", "Category", "Name", "Detected", "Value", "Detail", "Source"], rows.map(({ run, result }) => `
      <tr class="${result.detected ? "diff-hot" : ""}">
        <td>${phaseChip(run.phase)}</td>
        <td>${escapeHtml(result.category)}</td>
        <td class="mono">${escapeHtml(result.name)}</td>
        <td>${badge(result.detected ? "yes" : "no", result.detected ? "bad" : "ok")}</td>
        <td class="mono">${escapeHtml(result.value || "")}</td>
        <td>${escapeHtml(result.detail || "")}</td>
        <td>${escapeHtml(run.source)}</td>
      </tr>`).join(""));
  }

  api.render = function render(els) {
    renderRunSelectors(els);
    renderSummary(els);
    renderCategoryFilter(els);
    renderCompareSummary(els);

    if (api.state.runs.length === 0) {
      els.view.innerHTML = `<div class="empty">Load PhantomHvDetectionLab artifacts to light up the console.</div>`;
      return;
    }

    if (api.state.view === "compare") {
      renderCompare(els);
    } else if (api.state.view === "timing") {
      renderTiming(els);
    } else if (api.state.view === "detections") {
      renderDetections(els);
    } else if (api.state.view === "phantom") {
      renderGeneric(els, "phantom", "No Phantom rows match the current filters.");
    } else if (api.state.view === "kernel") {
      renderGeneric(els, "kernel-probe", "No kernel-probe rows match the current filters.");
    } else {
      renderGeneric(els, null, "No rows match the current filters.");
    }
  };
})();
