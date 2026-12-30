/** The parts the page uses of a release in GitHub's list. */
export interface Release {
  tag_name: string;
  html_url: string;
  published_at: string;
  assets: { name: string; browser_download_url: string }[];
}

/** A dev build's tag ends in its run number, which only goes up. Its date can lag, as Mac builds may wait for hours. */
const run = ({ tag_name }: Release) => Number(/^v[\d.]+-dev\.(\d+)$/.exec(tag_name)?.[1] ?? 0);

export const newestDev = (releases: Release[]) => releases.filter(run).sort((a, b) => run(b) - run(a))[0];
