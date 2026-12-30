import { isMuted, play, setMuted, start } from "tonette/vanilla";
import { site } from "../data/site";
import { newestDev, type Release } from "../lib/releases";

const all = <T extends HTMLElement>(selector: string, from: ParentNode = document) => [
  ...from.querySelectorAll<T>(selector),
];
const platform = navigator.platform.toLowerCase();
const onMac = /mac|iphone|ipad/.test(platform);
const onWindows = platform.startsWith("win");

// The poster is the key: press it, and the stage shows the live launcher or hides again.
const poster = document.querySelector<HTMLButtonElement>(".poster");
const stage = document.querySelector<HTMLElement>("#stage");
if (poster && stage) {
  let launcher: Promise<{ focus: () => void }> | undefined;
  const close = () => {
    poster.setAttribute("aria-pressed", "false");
    stage.hidden = true;
    play("open", { transpose: -5 });
    poster.focus({ preventScroll: true });
  };
  poster.addEventListener("click", async () => {
    const shown = poster.getAttribute("aria-pressed") !== "true";
    if (!shown) {
      close();
      return;
    }
    poster.setAttribute("aria-pressed", "true");
    stage.hidden = false;
    play("open");
    if (!launcher) {
      const base = import.meta.env.BASE_URL.replace(/\/?$/, "/");
      launcher = import(/* @vite-ignore */ `${base}app/launcher.js`).then(({ openStage }) =>
        openStage(stage),
      );
    }
    const handle = await launcher;
    if (poster.getAttribute("aria-pressed") === "true") handle.focus();
  });
  // The launcher floats over the page. A click outside it or Escape closes it.
  stage.addEventListener("pointerdown", (event) => {
    if (event.target === stage) close();
  });
  addEventListener(
    "keydown",
    (event) => {
      if (event.key === "Escape" && !stage.hidden) {
        event.preventDefault();
        event.stopPropagation();
        close();
      }
    },
    true,
  );
}

// A choice of systems shows one of them, the visitor's own first.
const choose = (group: string, parts: string, key: string, first: string) => {
  const tabs = document.querySelector<HTMLElement>(group);
  if (!tabs) return;
  const picks = all<HTMLButtonElement>("[data-pick]", tabs);
  const show = (id: string | undefined) => {
    for (const pick of picks) pick.setAttribute("aria-pressed", String(pick.dataset["pick"] === id));
    for (const part of all(parts)) part.hidden = part.dataset[key] !== id;
  };
  for (const pick of picks) pick.addEventListener("click", () => show(pick.dataset["pick"]));
  tabs.hidden = false;
  show(first);
};
choose("[data-layouts]", "#keys [data-layout]", "layout", onMac ? "mac" : "pc");
choose("[data-systems]", "#get [data-system]", "system", onMac ? "mac" : onWindows ? "windows" : "linux");

// Every merge publishes a dev build with a new file name, so the page asks GitHub for the newest one.
// Until it answers, or if it doesn't, the links lead to the page that lists all builds.
const linkBuilds = async () => {
  const answer = await fetch(site.releasesApi, { signal: AbortSignal.timeout(10_000) });
  if (!answer.ok) return;
  const newest = newestDev((await answer.json()) as Release[]);
  if (!newest) return;
  for (const link of all<HTMLAnchorElement>("[data-file]")) {
    const file = newest.assets.find(({ name }) => name.endsWith(`-${link.dataset["file"]}`));
    link.href = file?.browser_download_url ?? newest.html_url;
  }
  const build = document.querySelector<HTMLElement>("[data-build]");
  if (!build) return;
  const day = new Date(newest.published_at).toLocaleDateString("en-GB", { day: "numeric", month: "long" });
  build.textContent = `Newest: ${newest.tag_name.slice(1)}, ${day}.`;
  build.hidden = false;
};
linkBuilds().catch(() => {});

// A real key press moves the drawn key. Nothing is stopped, so the browser's own shortcuts still work.
const press = (event: KeyboardEvent, down: boolean) => {
  for (const cap of all("[data-code]"))
    if (cap.dataset["code"] === event.code || cap.dataset["code"] === event.key)
      cap.toggleAttribute("data-down", down);
};
const release = () => {
  for (const cap of all("[data-down]")) cap.removeAttribute("data-down");
};
addEventListener("keydown", (event) => press(event, true));
// A Mac sends no keyup for a letter held with Command, so letting go of Command lets go of all.
addEventListener("keyup", (event) => (event.key === "Meta" ? release() : press(event, false)));
addEventListener("blur", release);

// Sounds, made as they play. Nothing is heard until the first press on the page.
start();

// The header's switch. The choice is kept in the visitor's browser.
const sound = document.querySelector<HTMLButtonElement>("[data-sound-switch]");
if (sound) {
  const label = () => (sound.textContent = isMuted() ? "Sound off" : "Sound on");
  sound.addEventListener("click", () => {
    setMuted(!isMuted());
    label();
    play("toggle"); // Silent when it has just been turned off.
  });
  label();
  sound.hidden = false;
}
