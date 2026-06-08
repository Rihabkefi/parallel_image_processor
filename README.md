# Parallel Image Processor

**Module** : Traitement Intensif, Parallèle & Benchmarking  
**École** : ESPRIT 2024/2025

## Description
Outil de traitement parallèle d'images en C utilisant les API POSIX.
Applique des filtres (grayscale, blur, sepia, resize) en parallèle
via fork() et pthreads avec IPC et synchronisation.

## Concepts implémentés
- Multiprocessus configurables : fork()
- Multithreads configurables : pthread_create()
- IPC Queue : msgget / msgsnd / msgrcv
- IPC Pipe : pipe() / read() / write()
- Mémoire partagée : shmget / shmat
- Sémaphore POSIX : sem_wait / sem_post
- Barbier Endormi : dispatcher + sem_wait
- Philosophes Dîneurs : accès concurrent fichiers output
- Librairie existante : ImageMagick (convert)
- Benchmarking : 7 configurations comparées

## Installation
```bash
sudo apt install imagemagick
make
```

## Utilisation
```bash
./imgprocessor --processes 4 --threads 2 --filter grayscale
./imgprocessor --processes 4 --threads 2 --filter blur
./imgprocessor --processes 4 --threads 2 --filter sepia
./imgprocessor --processes 4 --threads 2 --filter resize
./imgprocessor --benchmark --filter grayscale
```
