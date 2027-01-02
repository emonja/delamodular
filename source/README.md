# Build notes

Each directory is a separate VCV Rack 2 plugin project. Encoders contains Baudot and Samuel; Narrow includes hidden models for compatibility with old patches.

Install the compatible Rack SDK and dependencies using the [VCV Rack build guide](https://vcvrack.com/manual/Building). Set `RACK_DIR` to the extracted SDK path and run `make` and `make dist` in the appropriate directory. Current Windows packages were prepared for Rack 2.6.6. Follow the platform-specific build guide; Windows binaries will not work on macOS or Linux.

- `encoders/`: Encoders 2.0.1, Windows build script and tests.
- `maybe/`: MAYBE 2.0.0 and its test source.
- `narrow/`: Narrow 2.0.3, including legacy compatibility models.
- `ontological/`: Ontological 2.0.3.
- `pitch/`: Pitch 2.0.1.

These are the corresponding Windows build inputs. Original manifests are unchanged; refer to the root README licensing note. No SDK, compiler or compiled objects are included.

