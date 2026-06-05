(function () {
  "use strict";

  const api = window.HvReport;
  const els = {
    fileInput: document.getElementById("fileInput"),
    dropZone: document.getElementById("dropZone"),
    clearBtn: document.getElementById("clearBtn"),
    warnRatio: document.getElementById("warnRatio"),
    metricSelect: document.getElementById("metricSelect"),
    summary: document.getElementById("summary"),
    compareSummary: document.getElementById("compareSummary"),
    baselineSelect: document.getElementById("baselineSelect"),
    targetSelect: document.getElementById("targetSelect"),
    searchBox: document.getElementById("searchBox"),
    categoryFilter: document.getElementById("categoryFilter"),
    diffMode: document.getElementById("diffMode"),
    view: document.getElementById("view"),
    tabs: Array.from(document.querySelectorAll(".tab"))
  };

  async function readFiles(files) {
    /*
     * Loading is additive so users can drag native, loaded, hooks, and kernel
     * probe captures in any order, then change baseline/target selection
     * without reloading the page.
     */
    const failures = [];
    const start = api.state.runs.length;
    for (const [offset, file] of Array.from(files).entries()) {
      try {
        api.state.runs.push(await api.parseFile(file, start + offset));
      } catch (error) {
        failures.push(`${file.name}: ${error.message}`);
      }
    }
    if (!api.state.baselineId || !api.state.targetId) {
      api.pickDefaultRuns();
    }
    if (failures.length > 0) {
      alert(`Some files could not be loaded:\n\n${failures.join("\n")}`);
    }
    api.render(els);
  }

  els.fileInput.addEventListener("change", (event) => readFiles(event.target.files));
  els.clearBtn.addEventListener("click", () => {
    api.state.runs = [];
    api.state.baselineId = "";
    api.state.targetId = "";
    els.fileInput.value = "";
    api.render(els);
  });

  els.dropZone.addEventListener("dragover", (event) => {
    event.preventDefault();
    els.dropZone.classList.add("drag");
  });

  els.dropZone.addEventListener("dragleave", () => {
    els.dropZone.classList.remove("drag");
  });

  els.dropZone.addEventListener("drop", (event) => {
    event.preventDefault();
    els.dropZone.classList.remove("drag");
    readFiles(event.dataTransfer.files);
  });

  els.baselineSelect.addEventListener("change", () => {
    api.state.baselineId = els.baselineSelect.value;
    api.render(els);
  });

  els.targetSelect.addEventListener("change", () => {
    api.state.targetId = els.targetSelect.value;
    api.render(els);
  });

  for (const input of [els.searchBox, els.categoryFilter, els.diffMode, els.metricSelect, els.warnRatio]) {
    input.addEventListener("input", () => api.render(els));
    input.addEventListener("change", () => api.render(els));
  }

  for (const tab of els.tabs) {
    tab.addEventListener("click", () => {
      // Tabs share the same filtered run state; switching views should never
      // discard loaded artifacts or compare selections.
      api.state.view = tab.dataset.view;
      for (const other of els.tabs) {
        other.classList.toggle("active", other === tab);
      }
      api.render(els);
    });
  }

  api.render(els);
})();
