# Stage Control — appli Android

Appli Android de pilotage des passerelles Raspberry ([`rpi_bridge/`](../rpi_bridge/)) : amplis PPA1200 et
préampli Rotel RSP-1068. Elle utilise l'API HTTP de la page Stage Control (mêmes routes que les pages
web) : rien à installer sur le Raspberry.

- **Accueil** : toutes les passerelles et leurs appareils en direct (température, volume, canaux, entrée
  du Rotel). Marche / arrêt de chaque ampli et du préampli sans ouvrir la passerelle. Recherche
  automatique sur le Wi-Fi du téléphone (/24, port 80), ou ajout par adresse.
- **Ampli** : un module par canal (ou un seul en pont) : bouton de volume, marche / arrêt, voyants
  Signal / Clip / Protect, puissances RMS et crête, température, alimentation, limiteur, réarmement de
  la protection DC. « Tout allumer / Tout éteindre ». Réglages générés depuis `/api/meta` (pont,
  synchro, limiteurs, volume max…) et enregistrement dans l'EEPROM.
- **Rotel** : afficheur, volume, veille, mute, entrées aux noms appris, tonalité et niveaux, modes
  d'écoute, zone 2.
- **Système** : état du Raspberry et de MQTT, noms des amplis, rôle des ports USB, redémarrage et
  extinction. Les réglages MQTT, les identifiants et la mise à jour du Mega s'ouvrent dans le navigateur.

Pensé pour la scène :

- les boutons rotatifs se tournent **en relatif** : toucher un bouton ne fait pas sauter le volume,
  et une vibration marque chaque cran ;
- les **touches de volume du téléphone** règlent l'appareil affiché (Rotel, ou ampli : canal 1 en pont
  ou en synchro, les deux canaux sinon). Option dans le menu ⋮ ;
- option « Garder l'écran allumé » ;
- confirmation avant d'éteindre un ampli, de passer en pont ou de réarmer une protection ;
- interrogation de l'onglet affiché seulement, mise en pause appli en arrière-plan.

## Installation

Android 8.0 ou plus récent. APK : `gradlew assembleRelease`, puis
`app/build/outputs/apk/release/app-release.apk` (signé avec la clé de débogage locale, pour une
installation directe hors Play Store).

Identifiants : ceux de la page Stage Control (**admin / changeme** par défaut), à saisir dans la fiche de
la passerelle s'ils ont été changés. Le nom `<nom>.local` n'est pas résolu par toutes les versions
d'Android : préférer l'adresse IP.

## Compilation

JDK 17 (`JAVA_HOME`) et SDK Android, plateforme 35 (`local.properties` : `sdk.dir=...`, ou `ANDROID_HOME`).

```
gradlew assembleDebug            # app/build/outputs/apk/debug/app-debug.apk
gradlew installDebug             # sur le téléphone ou l'émulateur branché (adb)
gradlew assembleRelease          # APK réduit par R8
```

Dans VS Code, lancer ces commandes depuis le terminal du dossier `android_companion`. Android Studio
ouvre le dossier tel quel ; régler alors le JDK de Gradle sur 17.

Kotlin, Jetpack Compose (Material 3), OkHttp ; aucune autre dépendance.
