# Sharing source safely

Treat an active development checkout as private. A working directory can contain device backups, ignored files and Git references with older snapshots. A normal source archive of a reviewed commit includes only tracked files.

## What stays local

- Keep captures, signed images, firmware, tool archives, Wi-Fi profiles, SSH and signing keys, device pins and install manifests in ignored `local/` or separate private storage. Back them up securely before changing a device. The WSL builder also uses `~/.local/state/t3-phone/` outside Git.
- Keep app profiles, cookies, service logs, credentials, provider state, pairing links, environment IDs, personal notes, audio samples, photos and screenshots out of commits. Describe observed behavior in your own words.
- Use documentation addresses such as `192.0.2.80` and placeholders. Check author and committer names, emails and timezone offsets. Configure a public alias or a private email relay before creating public history.
- Add only reviewed paths by name. Check for ignored files already tracked. Avoid `git add -f`, a mirror push or a zip of the working directory. A deleted file can remain in history.

## Review a change

Run from the repository root after staging. The guard reads the actual Git blobs, including paths staged before a later edit to the working copy. It reports categories and locations without reproducing matching lines.

~~~sh
git diff --cached --stat
git diff --cached --check
git ls-files -ci --exclude-standard
python -B tools/check_public.py
python -B -m unittest discover -s tools -p "test_*.py"
~~~

Review the staged diff privately. The ignored-file list should be empty. The checker is intentionally conservative and does not prove authorship or license compliance. Review every new binary, its metadata and origin before changing an approved digest. Also run an independent secret scanner such as [Gitleaks](https://github.com/gitleaks/gitleaks) with redaction enabled.

## Export

For a single source snapshot use `git archive --format=zip --output=local/source.zip HEAD` after checking `python -B tools/check_public.py HEAD`. Create the ignored output directory first. Never share the whole checkout or its `.git` directory.

For a bundle with history, inspect **all ancestors of the named branch**, including commit metadata, changes since deleted and merge parents. Use `git bundle create local/source.bundle refs/heads/master` only for that reviewed branch, substituting the actual name as appropriate. Inspect `git bundle list-heads local/source.bundle`, verify the bundle and clone it into an empty private directory. Test that clone and scan its history. Do not include checkpoint refs, stashes or unrelated branches. If in doubt, prefer the single-commit archive.

If a secret has already left the machine, revoke or rotate it. Removing a file from the tip alone cannot undo disclosure.
