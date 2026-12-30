# PPA Control — passerelle Raspberry Pi (amplis PPA1200 et préampli Rotel RSP-1068)

**PPA Control** est l'interface web du Raspberry. Elle pilote jusqu'à **3 amplis PPA1200** reliés
en USB à leur Arduino Mega 2560, ainsi qu'un **préampli Rotel RSP-1068** relié par un adaptateur
USB-RS232, et assure la communication MQTT avec Home Assistant. Le Raspberry fonctionne **en parallèle
de la passerelle ESP32** : le Mega sert les deux liaisons (Serial3 pour l'ESP32, port USB pour le Raspberry).

Le Mega doit être en **firmware 2.3.1 ou plus récent** :

* 2.3.0 corrige le contrôle de la trame : les versions 2.0.0 à 2.2.0 refusaient toutes les commandes
  reçues, y compris celles de l'ESP32 ;
* 2.3.1 applique la synchronisation du volume (mode stéréo) aux commandes à distance : l'autre canal
  suit du même écart, comme avec les boutons +/- de l'écran.

## Installation

```sh
scp -r rpi_bridge <utilisateur>@<ip>:~/
ssh <utilisateur>@<ip> 'cd rpi_bridge && sudo ./install.sh'
```

`install.sh` installe `python3-paho-mqtt` et `avrdude` si nécessaire, puis copie les fichiers dans
`/opt/ppa1200`. Il installe aussi la règle udev (ModemManager ignore les adaptateurs), le service
systemd `ppa1200`, et les unités `ppa1200-poweroff` / `ppa1200-reboot` (`.path` + `.service`).
Celles-ci exécutent l'extinction et le redémarrage demandés depuis la page, car le service lui-même
n'est pas root : la page dépose un fichier dans `/run/ppa1200`. Ce dossier est vidé à chaque
démarrage, donc une demande restée en attente ne peut pas éteindre le Raspberry au démarrage suivant. Les données (configuration, noms d'entrées du Rotel) sont dans `/var/lib/ppa1200`.

Journal : `journalctl -u ppa1200 -f`

## Page web (PPA Control)

`http://<nom>.local/` ou `http://<ip>/`, identifiants par défaut **admin / changeme**. Changez-les
dans *Réglages & MQTT → Accès à la page*.

![Page d'un ampli PPA1200 : onglets des appareils, volume, marche/arrêt, puissance RMS et crête, température, alimentation et limiteur de chaque canal](../Docs/Img/stage_control_amp.png)

![Page du préampli Rotel RSP-1068 : afficheur, volume, veille et mute, entrées aux noms appris, tonalité et niveaux, modes d'écoute, zone 2](../Docs/Img/stage_control_rotel.png)

| Page | Rôle |
|------|------|
| `/` | amplis PPA1200 : tableau de bord d'un ampli. Les onglets permettent de passer d'un ampli à l'autre et au Rotel. Le message de l'ampli s'efface au bout de 30 s. |
| `/rotel` | préampli Rotel RSP-1068 : afficheur, volume, mute, marche/arrêt, entrées, tonalité, caisson/centre, modes d'écoute, zone 2 (marche/arrêt, volume, mute, entrée) |
| `/settings` | état du Raspberry (redémarrer, éteindre), noms des amplis, rôle de chaque port USB, MQTT, accès à la page |
| `/update` | mise à jour du firmware d'un Mega (`.hex`, flashé par avrdude) |

## Ports USB

Chaque port est repéré par son emplacement physique (`/dev/serial/by-path`). Brancher un appareil sur
un autre port change donc son identité. Un nouvel adaptateur est d'abord écouté pour savoir si c'est
un Mega (trames d'état). Sinon, le Raspberry tente le protocole Rotel ; il faut alors que le préampli
soit allumé. Un port non identifié est réessayé toutes les minutes. Le rôle (Ampli 1 à 3, Préampli
Rotel, Ignoré) peut être fixé dans *Réglages → Ports USB*.

L'adaptateur CH340 du Mega réinitialise la carte à la première ouverture du port après son
branchement (ligne DTR). Le service garde ensuite DTR haut, si bien qu'un redémarrage du service ne
réinitialise plus le Mega.

Un **redémarrage du Raspberry** (bouton *Redémarrer* ou coupure de courant) fait en revanche repartir
chaque Mega à la première réouverture de son port : un ampli en marche s'éteint alors, sauf si son
démarrage automatique est activé. Une **extinction** du Raspberry ne touche pas aux amplis ni au
préampli, qui continuent de fonctionner seuls tant qu'il reste éteint.

## MQTT / Home Assistant

À régler dans *Réglages & MQTT* (broker, port, utilisateur, mot de passe, préfixe `ppa1200`). La
découverte Home Assistant est automatique.

* Amplis : `ppa1200/ampN/state`, `ppa1200/ampN/msg`, `ppa1200/ampN/link`, commandes
  `ppa1200/ampN/cmd/<clé>`
* Raspberry : `ppa1200/rpi/status` (`online` / `offline`, message de dernière volonté)
* Rotel : mêmes sujets et `unique_id` que le script `rotel_serial_mqtt.py` V4 (`rotel/preamp/state`,
  `rotel/preamp/availability`, `rotel/preamp/command`, `rotel/preamp/set/...`). Les entités Home
  Assistant existantes sont donc reprises. **L'ancien script ne doit plus tourner**, sinon les deux
  programmes répondent aux mêmes commandes.
* Zone 2 du Rotel : `rotel/preamp/set/zone2_source` (nom affiché, ex. `VINYLE`), `zone2_power`
  (`ON`/`OFF`), `zone2_volume` (`UP`/`DOWN`) et `zone2_mute` (`ON`/`OFF`/`TOGGLE`). L'état publié
  contient `zone2_source`, `zone2_volume` et `zone2_power`.

## Rotel : zone 2

Commandes de type `0x16` (clés 0x02 à 0x09 pour les entrées, comme la zone principale). Le préampli
n'envoie un retour que pour l'entrée et le volume de la zone 2 (« ZONE   VINYLE », « ZONE VOL 51 »,
affichés quelques secondes), aussi bien en marche qu'en veille. La marche/arrêt et le mute de la
zone 2 ne sont pas relus : la page indique la dernière commande envoyée. En veille, le préampli
répond aux commandes de la zone 2 par une trame courte (`fe 03 05 10 ..`) puis par un afficheur vide.
Ces trames ne le font pas passer « en ligne ».

## Rotel : tonalité et niveaux

Basses, aigus, caisson et centre se règlent avec des boutons rotatifs. La valeur est envoyée au
relâchement, puis atteinte pas à pas en relisant l'afficheur après chaque appui. Pour le caisson et
le centre, on appuie d'abord sur SUB ou CENTER, puis sur ▲ ▼ (`OSD_UP` / `OSD_DOWN`) ; ◄ ► sont sans
effet. Une consigne plus récente remplace celles encore en attente pour le même réglage.

## Rotel : noms des entrées

Les noms affichés par le préampli (VINYLE, TV O1...) sont appris quand on choisit une entrée, ou en
une fois avec « Apprendre les noms », qui passe par toutes les entrées puis revient à l'entrée de
départ. Ils sont enregistrés dans `/var/lib/ppa1200/rotel_sources.json`, au même format que le fichier
`rotel_sources.json` de l'ancien script, qu'on peut donc recopier.
