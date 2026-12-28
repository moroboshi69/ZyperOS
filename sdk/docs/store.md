# Send it to the store

Your app gets into the store through one pull request that adds one small text file. The catalog then builds your app from its source, checks it, and lists it. This page has the steps, the file, and what happens after. The catalog opens with ZyperOS 1.1.3.

## Before you send it

1. Run the app on your computer as each shape of handheld: `zyper run --as`, for a 4:3, a 16:9 and a square screen.
2. Run it on a real handheld: [On a handheld](handheld.md).
3. Make `zyper check --strict` pass. It is most of what the catalog checks. A warning there is a refusal here.
4. Put your name in `LICENSE` and in the manifest's `by`, and your repository's address in `source`.
5. Add one to five pictures of the app, `shots/1.png` to `shots/5.png`. [A script for the buttons](script.md) takes them from the app itself.

- **Send it from the account that owns the source's repository.** From any other account, a maintainer decides every time.

## What your repository must have

| | |
|---|---|
| An open license | Its SPDX name in the manifest, its text in `LICENSE`. |
| A tag for the version | The catalog builds the commit that the tag points at. |
| Everything the build needs | The build has no network: no download in a build step, and no submodule. A file too large for a repository, such as a typeface, can come from its own project's release, once the catalog's list names it: the catalog's CONTRIBUTING has how. |
| Nothing of your computer | The same commit must make the same pack two times. A date, a random number or a path of your computer in the program makes two packs, and is refused. |

- **No `build` folder.** That folder is `zyper`'s own to make, and the catalog refuses a source that brings one.
- **Pictures at 640 x 480 or 1024 x 768**, one to five, taken from the app itself.

## The pull request

The catalog is one repository, `ZyperOS-Apps`, public from the day that it opens. Your app is one file there, `apps/<id>/app.txt`. A pull request adds that file and nothing else: one app for each pull request.

```keys title="apps/lantern-run/app.txt"
id        lantern-run
source    https://git.example.org/ana/lantern-run
tag       v1.0.0
commit    3f1c9e0d2b7a4c58e6f1a9d0b2c3e4f5a6b7c8d9
subdir    .
tested    pixel2
```

| Line | What you write |
|---|---|
| `id` | The id in your `zyper.manifest`. It is also the folder's name. |
| `source` | Your repository: an `https://` address that anyone can clone. |
| `tag` | The version's tag. |
| `commit` | The commit that the tag points at, its full hash. |
| `subdir` | The folder of the repository that has `zyper.manifest`. `.` for its top. |
| `tested` | The handhelds you ran it on, by their ids. |

The name, the version, the build number, the license and what the app asks for are read from your manifest at that commit. You do not write them again.

The pull request's form asks three things: which handheld you tested on, what each permission is for, and how much of the app a language model wrote.

## What happens then

1. A robot builds your commit two times, with no network, and compares the two packs.
2. It runs every check and writes a report on the pull request. [What the catalog checks](rules.md) has each rule.
3. Fix what it finds in your own repository, tag again, and put the new tag and commit in the same pull request.
4. Your app gets an item on the [ZyperOS Board](https://zyperos.com/board). A maintainer decides what the robot flags, and some things every time: an app's first use of the internet, every version that asks for the whole card, and a sender who does not own the source. After a clear answer the app is out 48 hours later, and a report stops that wait.
5. When it is approved, the pull request merges, and the store lists your app on each handheld that can run it: one that starts apps, at your app's level, with every `needs` word of its manifest.

## A new version

Raise `build` in your manifest, tag the version, and open a pull request that changes `tag` and `commit` in your `app.txt`. The handheld compares the `build` numbers, never the versions. Players get the update by itself on Wi-Fi.

An update that asks for more than the version before it waits on the handheld, and asks the player before it installs. A no keeps the old version.

## Take an app out

On the app's Board item, or with a pull request that deletes its entry. The store no longer offers the app. Copies on handhelds keep working, and say No longer in the store.

A maintainer can also stop a build that is unsafe. A handheld that reads the new list refuses to start that build and older ones, says why, and offers the safe version or Remove. Both a leave and a stop can be undone on the item.

A report, a maintainer's hold and a refusal stay on the app. A new pull request does not take them away: a maintainer answers them.
