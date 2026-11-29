# Building Strata FX with GitHub Desktop

You only need to do the first part once. After that, every update takes three clicks.

## First time: put the project on GitHub

1. **Unzip** `StrataFX-v0.3-source.zip` somewhere permanent, e.g. `Documents/StrataFX`.
   Don't leave it in Downloads, because GitHub Desktop will keep watching this folder.
   (It contains a hidden `.github` folder. That's normal and it's important, so don't delete it.)

2. **Sign in.** Open GitHub Desktop and sign in with your GitHub account.
   - Windows: *File → Options → Accounts*
   - Mac: *GitHub Desktop → Settings → Accounts*

3. **Add the folder.** Go to *File → Add local repository…* and choose the `StrataFX` folder.
   GitHub Desktop will say *"This directory does not appear to be a Git repository"*.
   Click the blue link **"create a repository"** in that message.

4. **Create the repository.** In the window that opens:
   - Name: `StrataFX`
   - Leave *Initialize with a README* **unticked** (we already have one)
   - Git ignore / License: leave on *None*
   - Click **Create repository**.

5. **Publish.** Click **Publish repository** (the big button at the top).
   - *Keep this code private*: your choice. **Public is recommended**, because public projects get unlimited free
     build time. Private projects get 2,000 free minutes a month, and a Mac build counts 10×, so each full build
     uses roughly 300 of them.
   - Click **Publish repository**.

## Getting the plugin files

6. In GitHub Desktop, choose *Repository → View on GitHub*. Your browser opens the project page.
7. Click the **Actions** tab. You'll see a run called *Build* already going (a yellow dot).
   It takes about 15–25 minutes.
8. When it shows a **green tick**, click the run and scroll down to **Artifacts**. Download the one for your
   system: `StrataFX-Windows`, `StrataFX-macOS` or `StrataFX-Linux`.
9. Unzip it and copy `Strata FX.vst3` to your plugin folder (see README.md), then rescan plugins in your DAW.
   - A **red cross** means a build failed. Click the run, click the failed job (e.g. *Windows*), and copy the
     red error text to Claude.

## Every time there's a new version

1. Unzip the new version and **copy its contents over** your existing `StrataFX` folder (replace all files).
   Make sure the hidden `.github` folder comes along too.
2. GitHub Desktop now lists the changed files on the left. In the **Summary** box at the bottom left, type
   what changed (e.g. "v0.4 new filter"), then click **Commit to main**.
3. Click **Push origin** at the top. A new build starts automatically. Collect it from the **Actions** tab as above.

## Tips
- **Seeing hidden files** (to check `.github` is there): on Mac press `Cmd + Shift + .` in Finder. On Windows,
  open File Explorer and choose *View → Show → Hidden items*.
- **Your old Beads Textures repo** can stay as it is. This is a new, separate project.
- **Something looks wrong in GitHub Desktop?** *Repository → Show in Explorer/Finder* opens the exact folder it's
  watching.
