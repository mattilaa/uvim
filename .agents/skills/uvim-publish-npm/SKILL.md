---
name: uvim-publish-npm
description: Publish the latest uVim GitHub Release as the npm package @mattilaa/uvim on GitHub Packages or npmjs.com, or set up, test, or troubleshoot that pipeline. Use when asked to publish uVim to npm.
---

# Publish uVim to npm

`.github/workflows/publish-npm.yml` downloads the archives of the latest GitHub
Release, verifies their checksums, assembles one package with
`scripts/npm_package.py`, and installs it on every supported platform. It then
publishes to the chosen registry. The package template is `packaging/npm`.

npm versions are permanent: a published version cannot be replaced. Publish
only when the maintainer asks for it, and to the registry they name. If they
name none, ask whether they want `github`, `npmjs`, or `both`.

## Automatic publishing

After a GitHub Release, `release-coordinator.yml` dispatches this workflow with
the repository variable `NPM_REGISTRY` as the registry: `github`, `npmjs`, or
`both`. While the variable is unset, every release only does a dry run. Set it
when the maintainer has chosen a registry; include `npmjs` only after the
first-publish steps below are complete:

```sh
gh variable set NPM_REGISTRY --body github
```

## Publish a release by hand

Use this for the first publish, or when the automatic run failed.

1. Run `gh release view --json tagName,isDraft,url` and confirm the latest
   release is the intended one. If the version is not released yet, use the
   [release skill](../uvim-release/SKILL.md) first.
2. Dispatch a dry run and watch it by run ID with
   `gh run watch RUN_ID --exit-status`:

   ```sh
   gh workflow run publish-npm.yml --ref main \
     -f release_tag=vX.Y.Z -f registry=none
   ```

   The workflow file must be on `main` before it can be dispatched.
3. For the first publish to a registry, do its setup below.
4. Dispatch again with `registry=github`, `npmjs`, or `both`, and watch the run.
   A rerun skips a registry that already has the version.
5. Verify the result. The publish job log shows `+ @mattilaa/uvim@X.Y.Z`, and
   for npmjs.com `npm view @mattilaa/uvim@X.Y.Z version dist.integrity` finds it.
   Report the version, registries, run URL, and anything left to the maintainer.

## First publish to GitHub Packages

The workflow uses `GITHUB_TOKEN`, so no secret is needed. The first publish
creates a private package. The maintainer makes it public in the package's
settings on GitHub (profile → Packages → uvim → Package settings → Change
visibility). A public package cannot be made private again.

GitHub Packages requires a token even to install public packages. Users need a
classic personal access token with `read:packages`:

```sh
npm config set @mattilaa:registry https://npm.pkg.github.com
npm login --scope=@mattilaa --auth-type=legacy --registry=https://npm.pkg.github.com
npm install -g @mattilaa/uvim
```

## First publish to npmjs.com

These steps need the maintainer's npm login and two-factor authentication.
Hand them over; never ask for a password, token, or one-time code.

1. The maintainer needs an npm account or organization that owns the
   `@mattilaa` scope. If it is unavailable, change the name in
   `packaging/npm/package.json`, its README, and the workflow. GitHub Packages
   accepts only the `@mattilaa` scope.
2. The package has to exist before it has a settings page, so the maintainer
   publishes the first version with the package tested by the dry run:

   ```sh
   gh run download RUN_ID --name npm-package
   npm login
   npm publish ./uvim-npm.tgz --access public
   ```

3. Before the next release is published, the maintainer opens the package on
   npmjs.com, Settings → Trusted publishing → GitHub Actions, and enters owner
   `mattilaa`, repository `uvim`, workflow `publish-npm.yml`, no environment,
   with `npm publish` among the allowed actions. A new configuration must be
   used successfully within 2 days, so do this just before publishing.

Later versions are published by the workflow without a token.

## When it fails

- **Not the latest release**: older versions are refused because publishing
  moves the `latest` tag.
- **Publish jobs skipped**: the run was not on `main`, or `registry` was `none`.
- **npmjs.com 401, 403, or 404**: check that the trusted publisher matches the
  fields above, allows `npm publish`, and has not expired. `repository.url` in
  `package.json` must match the GitHub repository.
- **GitHub Packages 403**: check the package's Actions access for this
  repository.
- **Broken published version**: release a new patch version. The maintainer can
  run `npm deprecate @mattilaa/uvim@X.Y.Z "reason"` on npmjs.com.

After changing the package or workflow, run
`python3 -B tests/npm_package_test.py` and a dry run.
