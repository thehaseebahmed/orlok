import AxeBuilder from "@axe-core/playwright";
import { expect, test } from "@playwright/test";
import { readFileSync } from "node:fs";
import { installs } from "../src/data/install.ts";
import { next } from "../src/data/progress.ts";
import { site } from "../src/data/site.ts";

/** GitHub's list, with a build that came late, a full release and a build of an older version. */
const builds = ["v0.1.0-dev.9", "v0.2.0", "v0.1.0-dev.12", "v0.1.0-dev.10"].map((tag_name) => ({
  tag_name,
  html_url: `${site.releases}/tag/${tag_name}`,
  published_at: "2026-12-30T12:19:06Z",
  assets: installs
    .flatMap(({ files }) => files)
    .map((file) => ({
      name: `Orlok-${tag_name.slice(1)}-${file}`,
      browser_download_url: `${site.releases}/download/${tag_name}/Orlok-${tag_name.slice(1)}-${file}`,
    })),
}));
const onPhone = (name: string) => name.includes("phone");

test.beforeEach(async ({ page }) => {
  await page.route(site.releasesApi, (route) => route.fulfill({ json: builds }));
  await page.emulateMedia({ reducedMotion: "reduce" });
  await page.goto("./");
  await page.evaluate(() => document.fonts.ready);
});

test("nothing is wider than the screen", async ({ page }) => {
  const extra = await page.evaluate(() => {
    const wide = document.documentElement.clientWidth;
    return [...document.querySelectorAll("main *, header *, .foot *")]
      .filter((el) => !el.closest(".hand, .sr") && el.getBoundingClientRect().right > wide + 1)
      .map((el) => el.outerHTML.slice(0, 80));
  });
  expect(extra).toEqual([]);
});

test("buttons, tabs, keys and stamps stay on one line", async ({ page }) => {
  const wrapped = await page.evaluate(() =>
    [...document.querySelectorAll<HTMLElement>(".button, .link, .tabs button, .cap, .stamp, nav a")]
      .filter((el) => el.offsetParent)
      .filter((el) => {
        const words = document.createTreeWalker(el, NodeFilter.SHOW_TEXT, (node) =>
          node.parentElement?.closest(".sr") || !node.nodeValue?.trim() ? 2 : 1,
        );
        const lines: number[] = [];
        while (words.nextNode()) {
          const text = document.createRange();
          text.selectNodeContents(words.currentNode);
          lines.push(...[...text.getClientRects()].map((r) => r.top));
        }
        return Math.max(...lines) - Math.min(...lines) > 4;
      })
      .map((el) => el.textContent),
  );
  expect(wrapped).toEqual([]);
});

test("accessibility checks pass", async ({ page }) => {
  const { violations } = await new AxeBuilder({ page }).analyze();
  expect(violations.map(({ id, nodes }) => [id, nodes.map((n) => n.html.slice(0, 90))])).toEqual([]);
});

test("accessibility checks pass with the launcher open", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  await expect(page.locator("#stage .field")).toBeFocused();
  await expect(page.locator("#launcher-feedback")).toContainText("Notes");
  const { violations } = await new AxeBuilder({ page }).analyze();
  expect(violations.map(({ id, nodes }) => [id, nodes.map((n) => n.html.slice(0, 90))])).toEqual([]);
});

test("the page has no Works today section", async ({ page }) => {
  await expect(page.locator("#today")).toHaveCount(0);
  await expect(page.locator("body")).not.toContainText("Works today");
});

test("there are no screenshots", async ({ page }) => {
  // The only pictures are the drawn stage show's own small icons.
  expect(await page.locator("img:not(.demo-frame img)").count()).toBe(0);
});

test("on a phone the drawn stage show plays without the key", async ({ page }, testInfo) => {
  test.skip(!onPhone(testInfo.project.name), "phone only");
  await expect(page.getByRole("button", { name: "Press it & Try" })).toBeHidden();
  await expect(page.locator("#stage")).toBeHidden();
  const demo = page.locator("#show .demo-frame");
  await expect(demo).toBeVisible();
  await expect(demo).toHaveAccessibleName(/Orlok opens an app/);
  await expect(page.locator("#show .od-launcher")).toBeVisible();
  await expect(page.locator("#show .od-name", { hasText: "Firefox" })).toBeVisible();
  const icon = await page
    .locator("#show .od-row[data-selected] img")
    .evaluate((img) => (img as HTMLElement).offsetWidth);
  expect(icon).toBe(26);
  expect(await page.locator("#stage .live").count()).toBe(0);
});

test("pressing the key opens the live launcher", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  const key = page.getByRole("button", { name: "Press it & Try" });
  await expect(key.locator("svg text")).toHaveText("Press it & Try");
  await expect(page.locator("#show")).toBeHidden();
  const stage = page.locator("#stage");
  await expect(stage).toBeHidden();
  await expect(key).toHaveAttribute("aria-pressed", "false");
  await key.click();
  await expect(key).toHaveAttribute("aria-pressed", "true");
  await expect(stage).toBeVisible();
  const field = page.locator("#stage .field");
  await expect(field).toBeFocused();
  await expect(page.locator("#stage canvas").first()).toBeVisible();
  const feedback = page.locator("#launcher-feedback");
  await expect(feedback).toHaveAttribute("role", "status");
  await expect(feedback).toContainText("Notes");
  await page.keyboard.press("Escape");
  await expect(key).toHaveAttribute("aria-pressed", "false");
  await expect(stage).toBeHidden();
  await key.click();
  await expect(stage).toBeVisible();
  await expect(field).toBeFocused();
});

test("the stage has no backdrop and view buttons match the system tabs", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  const scene = page.locator("#stage .stage-scene");
  await expect(scene).toBeVisible();
  await expect(scene).toHaveCSS("background-image", "none");
  await expect(scene).toHaveCSS("background-color", "rgba(0, 0, 0, 0)");
  await expect(scene).toHaveCSS("border-top-width", "0px");
  await expect(scene).toHaveCSS("padding-top", "0px");
  await expect(page.locator("#stage .live")).toHaveCSS("background-color", "rgb(15, 15, 15)");
  const look = (locator: ReturnType<typeof page.locator>) =>
    locator.evaluate((el) => {
      const s = getComputedStyle(el);
      return {
        padding: s.padding,
        fontSize: s.fontSize,
        border: s.borderBottomWidth,
        transform: s.textTransform,
      };
    });
  const view = look(page.locator("#stage [data-view]").first());
  const system = look(page.locator("[data-systems] button").first());
  expect(await view).toEqual(await system);
  const gap = (locator: ReturnType<typeof page.locator>) =>
    locator.evaluate((el) => getComputedStyle(el).gap);
  expect(await gap(page.locator("#stage .stage-views"))).toBe(await gap(page.locator("[data-systems]")));
});

test("the launcher floats over the page and closes from outside", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  const key = page.getByRole("button", { name: "Press it & Try" });
  const keys = page.locator("#keys");
  const top = await keys.evaluate((el) => el.getBoundingClientRect().top + scrollY);
  await key.click();
  const stage = page.locator("#stage");
  await expect(stage).toHaveCSS("position", "fixed");
  const viewport = page.viewportSize()!;
  const box = (await stage.boundingBox())!;
  expect(Math.round(box.width)).toBe(viewport.width);
  expect(Math.round(box.height)).toBe(viewport.height);
  const launcher = (await page.locator("#stage .stage-launcher").boundingBox())!;
  expect(launcher.x).toBeGreaterThanOrEqual(0);
  expect(launcher.y).toBeGreaterThanOrEqual(0);
  expect(launcher.x + launcher.width).toBeLessThanOrEqual(viewport.width);
  expect(launcher.y + launcher.height).toBeLessThanOrEqual(viewport.height);
  const after = await keys.evaluate((el) => el.getBoundingClientRect().top + scrollY);
  expect(after).toBe(top);
  await page.mouse.click(5, 5);
  await expect(stage).toBeHidden();
  await expect(key).toHaveAttribute("aria-pressed", "false");
});

test("typing a sum answers in the launcher", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  const field = page.locator("#stage .field");
  await expect(field).toBeFocused();
  await page.keyboard.type("20% off 150");
  const feedback = page.locator("#launcher-feedback");
  await expect(feedback).toContainText("120");
  await expect(feedback).toContainText("1 of 1");
});

test("System Settings has no dead ink switch", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  const field = page.locator("#stage .field");
  await expect(field).toBeFocused();
  await page.keyboard.type("System Settings");
  await page.keyboard.press("Enter");
  const dialog = page.getByRole("dialog", { name: "System Settings" });
  await expect(dialog).toBeVisible();
  await expect(dialog).not.toContainText("Ink in the water");
  await expect(dialog).toContainText("Reduce motion");
});

test("without WebGPU the stage says so", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.addInitScript(() => {
    Object.defineProperty(Navigator.prototype, "gpu", { configurable: true, get: () => undefined });
  });
  await page.goto("./");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  const fallback = page.locator("#stage .stage-fallback");
  await expect(fallback).toBeVisible();
  await expect(fallback).toContainText("WebGPU");
  await expect(fallback).toHaveAttribute("role", "status");
  await expect(fallback).toBeFocused();
  await expect(page.locator("#stage .stage-hint")).toBeHidden();
});

test("the launcher switches views and opens an app window", async ({ page }, testInfo) => {
  test.skip(onPhone(testInfo.project.name), "desktop launcher");
  await page.getByRole("button", { name: "Press it & Try" }).click();
  const field = page.locator("#stage .field");
  await expect(field).toBeFocused();
  const views = page.getByRole("group", { name: "Launcher view" });
  const feedback = page.locator("#launcher-feedback");
  await views.getByRole("button", { name: "Clipboard", exact: true }).click();
  await expect(views.getByRole("button", { name: "Clipboard", exact: true })).toHaveAttribute(
    "aria-pressed",
    "true",
  );
  await expect(feedback).toContainText("of 9");
  await views.getByRole("button", { name: "Storage", exact: true }).click();
  await expect(feedback).toContainText("Home");
  await views.getByRole("button", { name: "Weather", exact: true }).click();
  await expect(feedback).toContainText("San Francisco");
  await views.getByRole("button", { name: "Schedule", exact: true }).click();
  await expect(feedback).toContainText("Birthday");
  await views.getByRole("button", { name: "Actions", exact: true }).click();
  await expect(views.getByRole("button", { name: "Actions", exact: true })).toHaveAttribute(
    "aria-pressed",
    "true",
  );
  await views.getByRole("button", { name: "Search", exact: true }).click();
  await expect(field).toBeFocused();
  await page.keyboard.type("notes");
  await page.keyboard.press("Enter");
  await expect(page.getByRole("dialog", { name: "Notes" })).toBeVisible();
});

test("the header turns sound off and on, and remembers it", async ({ page }) => {
  await page.getByRole("button", { name: "Sound on" }).click();
  await page.reload();
  await page.getByRole("button", { name: "Sound off" }).click();
  await expect(page.getByRole("button", { name: "Sound on" })).toBeVisible();
});

test("the credit links open in a new window", async ({ page }) => {
  const links = page.locator("#origins a");
  await expect(links).toHaveCount(2);
  for (const link of await links.all()) await expect(link).toHaveAttribute("target", "_blank");
});

test("the downloads are the newest dev build's files", async ({ page }) => {
  await expect(page.locator("[data-build]")).toHaveText("Newest: 0.1.0-dev.12, 30 December.");
  for (const { name, files } of installs) {
    await page.getByRole("button", { name, exact: true }).click();
    const links = page.locator("[data-file]:visible");
    await expect(links).toHaveCount(files.length);
    for (const [i, file] of files.entries())
      await expect(links.nth(i)).toHaveAttribute(
        "href",
        `${site.releases}/download/v0.1.0-dev.12/Orlok-0.1.0-dev.12-${file}`,
      );
  }
});

for (const [when, answer] of [
  ["limits the visitor", { status: 403, json: { message: "API rate limit exceeded" } }],
  ["has no dev build", { json: [builds[1]] }],
  ["sends something else", { body: "<html>" }],
  ["is down", undefined],
] as const)
  test(`the downloads lead to the Releases page when GitHub ${when}`, async ({ page }) => {
    let asked = 0;
    await page.route(site.releasesApi, (route) => {
      asked++;
      return answer ? route.fulfill(answer) : route.abort();
    });
    await page.reload({ waitUntil: "networkidle" });
    expect(asked).toBe(1);
    await expect(page.locator("[data-build]")).toBeHidden();
    for (const link of await page.locator("[data-file]").all())
      await expect(link).toHaveAttribute("href", site.releases);
  });

test("a release has every file the page offers", () => {
  const workflow = readFileSync(new URL("../../.github/workflows/release.yml", import.meta.url), "utf8");
  for (const file of installs.flatMap(({ files }) => files))
    expect(workflow).toMatch(new RegExp(`"[Oo]rlok-\\$VERSION-${file.replaceAll(".", "\\.")}"`));
});

test("the roadmap matches README.md", () => {
  const readme = readFileSync(new URL("../../README.md", import.meta.url), "utf8");
  const roadmap = [...readme.matchAll(/^\| \d+ \| \*\*(.+?)\*\*/gm)].map(([, feature]) => feature);
  expect(roadmap).toEqual(next.map(({ feature }) => feature));
});

test("the page has no Tinycast references", async ({ page }) => {
  const text = await page.evaluate(() => document.body.innerText);
  expect(text.toLowerCase()).not.toContain("tinycast");
});

test("a pressed key goes down on the page too", async ({ page }) => {
  await page.getByRole("button", { name: "Windows and Linux" }).click();
  const cap = page.locator("[data-code=KeyK]:visible");
  await page.keyboard.down("KeyK");
  await expect(cap).toHaveAttribute("data-down");
  await page.keyboard.up("KeyK");
  await expect(cap).not.toHaveAttribute("data-down");
});

test("every link inside the page leads somewhere", async ({ page }) => {
  const dead = await page.evaluate(() =>
    [...document.querySelectorAll<HTMLAnchorElement>("a")]
      .map((a) => a.getAttribute("href") ?? "")
      .filter((href) => !href.startsWith("https://") && !(href.length > 1 && document.querySelector(href))),
  );
  expect(dead).toEqual([]);
});

test("every file the page names is there", async ({ page, request }) => {
  const missing: string[] = [];
  const files = await page.evaluate(() =>
    [...document.querySelectorAll<HTMLElement>("link[href], img[src], source[srcset]")].flatMap((el) =>
      (el.getAttribute("srcset") ?? el.getAttribute("src") ?? el.getAttribute("href") ?? "")
        .split(", ")
        .map((part) => new URL(part.split(" ")[0]!, document.baseURI).href),
    ),
  );
  for (const file of files.filter((file) => file.startsWith("http://localhost")))
    if (!(await request.get(file)).ok()) missing.push(file);
  expect(files.length).toBeGreaterThan(3);
  expect(missing).toEqual([]);
});

test("without scripts, everything is still there", async ({ browser, baseURL }) => {
  const page = await (await browser.newContext({ javaScriptEnabled: false })).newPage();
  await page.goto(baseURL!);
  await expect(page.locator("[data-panel]:visible")).toHaveCount(3);
  await expect(page.locator(".caps:visible")).toHaveCount(14);
  await expect(page.locator(`[data-file][href="${site.releases}"]:visible`)).toHaveCount(7);
});

test("pictures", async ({ page }, { project }) => {
  // Bring the lazy pictures in before the full page is taken.
  for (const img of await page.locator("img:visible").all()) await img.scrollIntoViewIfNeeded();
  await page.waitForFunction(() => [...document.images].every((i) => !i.offsetParent || i.complete));
  await page.evaluate(() => scrollTo(0, 0));
  await page.screenshot({ path: `pictures/${project.name}-first.png` });
  await page.screenshot({ path: `pictures/${project.name}-page.png`, fullPage: true });
  for (const { id, name } of installs) {
    await page.getByRole("button", { name, exact: true }).click();
    await page.locator("#get").screenshot({ path: `pictures/${project.name}-get-${id}.png` });
  }
  await page.getByRole("button", { name: "Mac", exact: true }).click();
  await page.keyboard.down("Alt");
  await page.keyboard.down("Space");
  await page.locator("#keys").screenshot({ path: `pictures/${project.name}-keys.png` });
});
