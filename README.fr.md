# Mini RTOS pour le NXP LPC55S69 (Cortex-M33)

*[English version](README.md)*

Un petit système d'exploitation préemptif pour la carte **LPCXpresso55S69** (Arm Cortex-M33, MCUXpresso) : des tâches avec leur propre pile, un ordonnanceur à tour de rôle, des appels système via `svc`, la commutation de contexte dans `PendSV`, des sémaphores, des tâches en sommeil, et une couche de périphériques façon Unix (`open` / `read` / `write` sur `/dev/...`) avec des pilotes sous interruption.

> **Comment ce projet a été réalisé.** Il part du squelette du labo de systèmes d'exploitation de l'ENIB (code de démarrage, gestionnaires `SVC` / `PendSV`, listes de tâches et exemples fournis par l'équipe pédagogique). Après le cours, le noyau, la bibliothèque d'appels système, le système de fichiers virtuel et les pilotes ont été complétés. Tout est testé sur QEMU (voir [Tests](#tests)). Le code n'a pas encore tourné sur la carte physique.

![Pile d'une tâche et commutation de contexte](docs/img/context_switch.png)

## Fonctionnalités

- **Tâches** en mode thread non privilégié, chacune sur sa propre pile (PSP). Chaque pile est protégée par **PSPLIM** : un débordement déclenche une faute au lieu de corrompre la mémoire.
- **Tour de rôle préemptif** : SysTick à 1 ms et une tranche de temps de 10 ms. Une tâche idle (`WFI`) ne tourne que quand aucune autre tâche n'est prête.
- **Appels système** (`svc #n`) : la bibliothèque utilisateur (`source/oslib.c`) passe les arguments dans R0–R3, et `svc_dispatch` exécute la fonction du noyau en mode handler.
- **Commutation de contexte** dans `PendSV_Handler`, à la priorité la plus basse : il sauvegarde R4–R11, `CONTROL` et `EXC_RETURN` sur la pile de la tâche, puis restaure la tâche suivante.
- **Services bloquants** : `task_wait(ms)`, `task_yield()`, `task_kill()` (une tâche qui se termine est détruite automatiquement), sémaphores `sem_p` / `sem_v`.
- **Concurrence maîtrisée** : SVC, SysTick et les interruptions des pilotes partagent un même niveau de priorité. Ils ne s'interrompent donc jamais pendant la modification des listes de tâches. Une commutation demandée alors qu'une autre est déjà en attente est gérée correctement.
- **Système de fichiers virtuel** (`device/vfs.c`) : `open`, `close`, `read`, `write`, `ioctl`, `lseek` sur une table de périphériques.
- **Pilotes** (`device/target.c`) : `/dev/test` (fichier texte), `/dev/leds` (LED RGB), `/dev/swuser` (bouton utilisateur : `read` bloque la tâche jusqu'à ce que l'interruption du bouton la réveille).

## Appels système

| `svc` | Fonction utilisateur | Fonction du noyau |
|---|---|---|
| 0 | `test_add(a, b)` | `sys_add` |
| 1, 2 | `os_alloc(size)`, `os_free(ptr)` | `malloc`, `free` |
| 3 | `os_start()` | `sys_os_start` |
| 4 | `task_new(func, stacksize)` | `sys_task_new` |
| 5 | `task_id()` | `sys_task_id` |
| 6 | `task_kill()` | `sys_task_kill` |
| 7 | `task_yield()` | `sys_task_yield` |
| 8 | `task_wait(ms)` | `sys_task_wait` |
| 9 | `sem_new(init)` | `sys_sem_new` |
| 10, 11 | `sem_p(sem)`, `sem_v(sem)` | `sys_sem_p`, `sys_sem_v` |

## Organisation du dépôt

```
firmware/                projet MCUXpresso pour la LPCXpresso55S69
  kernel/kernel.c        ordonnanceur, tâches, sémaphores, répartiteur des appels système
  kernel/list.c          listes de tâches circulaires doublement chaînées
  kernel/syscalls.h      numéros des appels système
  source/oslib.c         bibliothèque côté tâches (appels svc)
  source/main.c          exemples MAIN_TEST, MAIN_EX1 ... MAIN_EX11
  startup/svc.s          SVC_Handler et PendSV_Handler (assembleur)
  device/vfs.c           système de fichiers virtuel
  device/target.c        pilotes : /dev/test, /dev/leds, /dev/swuser
tests/qemu/              tests du noyau sur QEMU (Cortex-M33)
docs/                    figure et script qui la génère
```

## Compiler et lancer sur la carte

1. Importer `firmware/` dans MCUXpresso IDE (*File > Import > Existing Projects into Workspace*).
2. Choisir un exemple en haut de `source/main.c` (`#define MAIN_EX1` … `MAIN_EX11`) : tour de rôle, sémaphores, mutex, LED, lecture bloquante du bouton, etc.
3. Compiler, flasher la LPCXpresso55S69 et ouvrir la console semihosting.

## Tests

`tests/qemu/run_tests.sh` fait deux choses :

1. Il compile toutes les sources du noyau, de la bibliothèque, du VFS, des pilotes et du démarrage avec les vrais en-têtes NXP.
2. Il exécute quatre scénarios sur la machine QEMU `mps2-an505`, un Cortex-M33 en état sécurisé comme le LPC55S69. Chaque scénario est compilé en `-O0` et en `-O2`.

```bash
# nécessite arm-none-eabi-gcc et qemu-system-arm (>= 7.2) dans le PATH
bash tests/qemu/run_tests.sh
```

| Scénario | Ce qui est vérifié | Résultat |
|---|---|---|
| Tour de rôle | 3 tâches qui ne rendent jamais la main avancent toutes | OK (-O0, -O2) |
| `task_wait` / `task_yield` / `task_kill` | les autres tâches tournent pendant qu'une dort, destruction explicite, destruction au retour, mémoire réutilisée | OK (-O0, -O2) |
| Sémaphores | producteur/consommateur, mutex partagé par 3 tâches : 600 incréments sans chevauchement | OK (-O0, -O2) |
| VFS + interruption | `open`/`read`/`lseek`/`close` et cas d'erreur, `read` bloqué jusqu'au réveil par une interruption | OK (-O0, -O2) |

Les LED et le vrai bouton ne peuvent être vérifiés que sur la carte.

## Limites

- Tour de rôle pur, sans priorités entre tâches.
- Les registres FPU S16–S31 ne sont pas sauvegardés lors d'une commutation : une seule tâche à la fois devrait utiliser les flottants.
- `malloc` est partagé entre le noyau et la bibliothèque C. Appeler `printf` depuis plusieurs tâches en même temps n'est pas protégé.
- Un appui sur le bouton sans tâche en attente dans `read` est ignoré.

## Crédits

Théo de Morais. Squelette du labo (code de démarrage, gestionnaires, listes de tâches, exemples) par l'équipe pédagogique de l'ENIB. Noyau, appels système, VFS et pilotes complétés après le cours. Le SDK MCUXpresso de NXP et CMSIS gardent leurs propres licences.
