# De la Modular

Experiments in time, signal, repetition and chance for VCV Rack 2. Designed by Esteban De la Monja.

[Module catalogue and manuals](https://delamodular.web.app/modules/) · [Pitch web tool](https://delamodular.web.app/) · [Metronomes web tool](https://delamodular.web.app/metronomos/)

| Module | Width | Version | Documentation | Windows x64 | Source |
| --- | ---: | --- | --- | --- | --- |
| Baudot | 20 HP | 2.0.1 | [Manual](public/modules/baudot/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/encoders/DeLaModularEncoders-2.0.1-win-x64.vcvplugin) | [Source](source/encoders/) |
| Samuel | 20 HP | 2.0.1 | [Manual](public/modules/samuel/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/encoders/DeLaModularEncoders-2.0.1-win-x64.vcvplugin) | [Source](source/encoders/) |
| Pitch | 8 HP | 2.0.1 | [Manual](public/modules/pitch/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/pitch/DeLaModularPitch-2.0.1-win-x64.vcvplugin) | [Source](source/pitch/) |
| MAYBE | 10 HP | 2.0.0 | [Manual](public/modules/maybe/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/maybe/DeLaModularMaybe-2.0.0-win-x64.vcvplugin) | [Source](source/maybe/) |
| Narrow | 20 HP | 2.0.3 | [Manual](public/modules/narrow/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/narrow/Narrow-2.0.3-win-x64.vcvplugin) | [Source](source/narrow/) |
| Ontological Metronomes | 30 HP | 2.0.3 | [Manual](public/modules/ontological/index.html) | [Download](https://raw.githubusercontent.com/emonja/delamodular/main/public/downloads/ontological/DeLaModularOntological-2.0.3-win-x64.vcvplugin) | [Source](source/ontological/) |

## Install

In Rack 2, choose **Help → Open user folder**, quit Rack, then put the compressed `.vcvplugin` into `plugins-win-x64`. Relaunch Rack and search for De la Modular. Encoders installs both Baudot and Samuel. These are direct distributions, not official VCV Library listings.

Prebuilt packages are Windows x64 only. The matching Rack SDK is needed for other platforms. Documentation is published to the existing Firebase website; downloads are served directly by GitHub. Use `firebase deploy --only hosting --project delamodular` from the repository root (after signing in to Firebase).

## Repository

- `public/modules/`: catalogue and six manuals, original panel artwork.
- `public/downloads/`: five versioned Windows x64 packages and checksums.
- `source/`: matching browsable plugin sources, SVGs, manifests and available tests. [Build notes](source/README.md).
- `public/index.html` and `public/metronomos/`: existing browser tools.

## Licensing

The existing root LICENSE and original Rack manifest license fields are retained. The manifests currently identify the plugins as proprietary; these metadata and the root CC0 license are inconsistent. The author should clarify the intended software and artwork license before third-party redistribution.

