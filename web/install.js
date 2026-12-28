const status = document.querySelector("#status");
const actions = document.querySelector("#actions");
const consent = document.querySelector("#consent");
const installer = document.querySelector("esp-web-install-button");
const connect = installer.querySelector("button");

async function prepareInstaller() {
  const manifestUrl = new URL("./manifest.json", location.href);
  try {
    const response = await fetch(manifestUrl, { cache: "no-store" });
    if (!response.ok) throw new Error("Missing manifest");
    const manifest = await response.json();
    const [build] = manifest.builds;
    const [part] = build.parts;
    if (manifest.name !== "Herald" || !/^\d+\.\d+\.\d+$/.test(manifest.version) ||
        manifest.builds.length !== 1 || build.chipFamily !== "ESP32-S3" ||
        build.parts.length !== 1 || part.offset !== 0 || part.path !== "factory_firmware.bin") {
      throw new Error("Unexpected release layout");
    }
    document.querySelector("#version").textContent = "v" + manifest.version;
    manifestUrl.searchParams.set("version", manifest.version);
  } catch {
    status.textContent = "The factory release is unavailable. Check your connection and reload this page.";
    return;
  }

  if (!window.isSecureContext || !navigator.serial) {
    status.textContent = "For USB access, open the HTTPS installer in desktop Chrome or Edge.";
    return;
  }
  try {
    await import("https://cdn.jsdelivr.net/npm/esp-web-tools@10.2.1/dist/web/install-button.js");
    installer.manifest = manifestUrl.href;
  } catch {
    status.textContent = "ESP Web Tools could not load. Check your connection and reload this page.";
    return;
  }

  consent.checked = false;
  consent.addEventListener("change", () => {
    connect.disabled = !consent.checked;
  });
  status.hidden = true;
  actions.hidden = false;
}

prepareInstaller();
