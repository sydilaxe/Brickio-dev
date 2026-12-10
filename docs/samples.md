# Sample files

How the TrimUI apps name, file and list the samples they record and load. `src/samplefs.c/h` does it, and
`src/namepop.c/h` is the pop-up that names them, so a take saved in one app reads the same in another.

## Names

A name is A-Z, 0-9 and '-', up to 24 characters, never starting or ending with '-' (`np_fit` makes any string
one). It is a safe file name on the SD card's FAT and on Linux, and it reads the same on every app's screen.

## Files

A sample is `<NAME><tail>`: the name, then what the app keeps after it from the first `_`, or only the
extension when there is nothing to keep.

| App | Example | The tail |
|---|---|---|
| Columbia Street | `FLIP_2BAR.wav`, `REC1_2BAR.wav` | the bars (and tempo or cut) the break is played at |
| Conduit | `AB_mix.wav`, `AB_t1.wav` ... `AB_t4.wav` | the mix and each track, saved together |
| HI5, RadioScan | `HAT.wav` | none: they only load |

Renaming keeps the tail, so a break stays in time and a take's mix and tracks stay together.
`sfs_split` splits a file name into the two.

## Folders

Each app has one samples folder, its root: Columbia Street's `breaks/` (each folder a set) and `rec/`,
Conduit's `recordings/`, HI5's `samples/`, RadioScan's `wav/`. Folders sit one deep under the root and are
named like samples. + NEW in the name pop-up starts at `SAMPLES1`, `SAMPLES2` ... (`sfs_fresh_folder`). An app
may leave a mark file in a new folder so it is listed while still empty (Columbia Street's `.sampleset`).
Folders whose names aren't names (made on a computer, say) are still read, but the pop-up doesn't offer them.

## Taken names

A move never overwrites (`sfs_move` answers `EEXIST`). Where the app saves several files together, it asks
`sfs_free_name` for the first of NAME, NAME-2, NAME-3 ... that is free for all of them. Columbia Street
refuses a taken name instead, with a message, since a break's name is how songs find it.

## Listing

`sfs_list_wavs` gives the `.wav` files in the root and in its folders, as `FOLDER/NAME_tail.wav`, by name
(the root's own first) or newest first. Dot files (`._` files a Mac leaves) are skipped.

## With the name pop-up

```c
static SfsPick pick;
sfs_pick_scan(&pick, rec_dir, "RECORDINGS", "SAMPLES"); /* root itself first, then its folders */
sfs_pick_open(&pick, "SAVE TAKE", start_name, sfs_pick_find(&pick, current_folder));
...
if (np_button(b) == NP_SAVED) {
    char name[NP_NAME_MAX + 1], dir[SFS_PATH], folder[NP_NAME_MAX + 1];
    if (sfs_pick_result(&pick, name, sizeof name, dir, sizeof dir, folder, sizeof folder, NULL, NULL) == 0)
        sfs_move(old_path, dir, name, tail, NULL, 0);
}
```
