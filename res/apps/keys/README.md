# App store keys

The public halves of the keys the app store's list must be signed with
(docs/apps.md, "The key"). plastron copies every `<key id>.pem` here into the
system image at `/etc/zyperos/catalog-keys/`, where the card cannot change
them, and the handheld's reader of the list checks its signature against
them (src/signed/appcat_kept.c).

- These are the store's own keys, never System Update's (`res/update/keys`).
  The two are apart on purpose: whoever holds the store's key can offer apps,
  which run in the box, and never a system. The reader refuses the update
  keys' folder, and `tools/catalog-key.sh` refuses to sign with a key that is
  in it.
- `tools/catalog-key.sh new` makes the private key (never in a repository, a
  container, or a job that runs a pack's code) and writes its public half
  here. Commit that file; the next image trusts it.
- An image built while this folder has no key has no store: there is no list
  it would take.
- To replace a key, add the new one here and keep signing with the old one
  until images with the new one are out; then remove the old file.
