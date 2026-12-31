# Data core store fixture: 328a722

The `dataCore/` directory of a guest account as the data core of
phi-data-core `328a7226694b35c6cac0daa546ce946bc487dbdc` (0.6.2, ABI 1.69,
data schema 13) wrote it, and `manifest.json`, what the client and the core
read from it right after it was written. This core shipped in the releases
0.1.6 and 0.1.7 with the data core as the default store. How the test uses
the fixture, and the rule that a fixture is never edited or regenerated to
make a newer core pass, are in `../datacore-store-580d488/README.md` and
`datacore/README.md`.

## What it holds

What `datacore-store-823f8e2` holds, with other ids: the palette with the
Mac's versioned encoding (`mac_json`) and the split bookmark of four panes
included.

The fixture's writer in `client/test/data_core_upgrade_unittest.cc` made
it. The store holds no key, no secret, no path and nothing of the machine:
the guest account id, random ids and wall-clock times, and made-up names
and local test addresses.

## How to regenerate

As `../datacore-store-580d488/README.md` says, with `datacore.lock` at this
revision and this directory's name. Ids are random: a regenerated fixture
has other ids and another manifest.
