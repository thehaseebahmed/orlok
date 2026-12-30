# Orlok's website

One static page, built with [Astro](https://astro.build).

```sh
npm install
npm run dev      # http://localhost:4321
npm run check    # types and formatting
npm run build    # writes dist/
npm test         # drives dist/ in a browser, at five sizes
```

`npm test` needs a browser once: `npx playwright install chromium`.

## The demos

The page has no screenshots. Its pictures of the launcher are drawn, in `src/demo/`, and may show only what
the app does. `src/stageshow/` holds the parts they use from
[Stageshow](https://github.com/benjitaylor/skills) (MIT), copied as they are.

## Keep it true

- `src/data/progress.ts` says what works where, and what is on the roadmap. Keep its roadmap titles in
  sync with `README.md`.
- `src/data/keys.ts` lists the keys.
- `src/data/install.ts` has the ends of the download files' names and the build-from-source commands. Tests check
  them against `release.yml` and `README.md`.

## The downloads

Every merge to `dev` publishes a pre-release with a new version in its file names, and GitHub's `releases/latest`
address skips pre-releases. So `src/scripts/page.ts` asks GitHub's API for the newest dev build when the page opens,
and points the links at its files. Without an answer, or without scripts, they lead to the Releases page.

## Where it lives

At https://orlok.thehaseebahmed.com, on GitHub Pages. A push to `dev` that changes `website/` or `README.md` builds it, tests it and puts
it online. A pull request only builds and tests.

The repository's Pages settings hold the domain, and need Source set to "GitHub Actions". With "Deploy from a
branch", GitHub tries to build the whole repository as a Jekyll site and fails.

`SITE_URL` in `.github/workflows/website.yml` is the address for the canonical link and the social card. A host
that serves the site from a folder also needs `BASE_PATH=/that-folder`.

## Sounds

[Tonette](https://tonette.maybepratik.com) makes them in `src/scripts/page.ts`. The system tabs sound by
themselves; the big key and the keyboard picker name theirs in `index.astro`. The demo is silent, as it runs
on its own. The header has the on/off switch. In development, Tonette's panel tunes the sounds.
