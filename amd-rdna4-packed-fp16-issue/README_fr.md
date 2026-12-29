# D3D12 sur AMD RDNA 4 — résultats FP32 erronés avec des poids FP16 compactés

[English version](README.md)

Sur Radeon RX 9060 XT, le premier vecteur du jeu B donne **−3 au lieu de −1** pour y[8]. WARP retrouve la valeur exacte calculée sur CPU. L’erreur se propage à la seconde couche. Le shader HLSL scalaire utilise `f16tof32` et calcule en FP32, sans LinAlg, arithmétique FP16 native ni opération de vague.

## Contournement

Remplacer les cinq attributs `[unroll]` de [Full.hlsl](Full.hlsl) par `[loop]`. [Loop.hlsl](Loop.hlsl) conserve les poids compactés et donne des résultats exacts sur les deux jeux. L’option DXC `-Od` fonctionne aussi. Le coût en temps reste à mesurer.

## Reproduire sans compiler

Depuis la racine du dépôt dans cmd.exe sous Windows x64, la première commande GPU suffit à reproduire le défaut en un seul dispatch. Les deux premiers essais demandent SM 6.6. Retirer l’argument 610 des deux dernières commandes pour ignorer SM 6.10.

```bat
cd prebuilt
repro.exe gpu Reduced.cso inputB.bin
repro.exe warp Reduced.cso inputB.bin
run_all.bat gpu 610
run_all.bat warp 610
```

Le résultat attendu est zéro erreur. Pour Reduced B, on observe **209 erreurs sur y et 123 sur z, soit 332 sur 4 352**. La première touche le vecteur 0. Le code de sortie vaut 0 pour un résultat exact, 1 pour un écart et au moins 2 en cas de problème technique. Chaque essai utilise un processus distinct. Vérifier les identifiants PCI affichés du premier adaptateur haute performance. Par défaut, WARP est celui de Windows. Pour utiliser la version 1.0.23 des essais, définir `WARP_DLL` avec le chemin absolu de la bibliothèque x64 d3d10warp.dll de confiance.

## Configuration testée

- AMD Radeon RX 9060 XT (RDNA 4, 1002:7590), 26.20.12.04 (32.0.32012.4004)
- Windows 11 x64 (26300), Agility SDK 1.621.0, DXC 1.10.2611.19, WARP 1.0.23

## Résultats

Chaque colonne compte les composantes incorrectes sur 256 vecteurs. Reduced écrit 17 composantes par vecteur, les autres variantes en écrivent 32. Strict et Full ont produit ici un DXIL identique.

| DXIL | DXC | RX 9060 XT A | RX 9060 XT B | WARP A / B |
|---|---|---:|---:|---:|
| Reduced | cs_6_6 -O3 | 323 | 332 | 0 / 0 |
| Full | cs_6_6 -O3 | 1275 | 1316 | 0 / 0 |
| Strict | cs_6_6 -O3 -Gis | 1275 | 1316 | 0 / 0 |
| NoOpt | cs_6_6 -Od | 0 | 0 | 0 / 0 |
| Loop | cs_6_6 -O3 | 0 | 0 | 0 / 0 |
| SM610 | cs_6_10 -O3 | 1275 | 1316 | 0 / 0 |

[GPU](output_rx9060xt.txt) · [WARP](output_warp.txt) · [DXIL](prebuilt/Reduced.dxil.txt) · [SHA-256](SHA256SUMS.txt)

Le journal AMD DevDriver contient un avertissement d’accès à AmdLog, y compris pour les essais exacts. Le programme a terminé la relecture et vérifié l’état du périphérique. Le décompte porte uniquement sur les écarts numériques.

## Symptôme

[Reduced.hlsl](Reduced.hlsl) écrit les 16 valeurs de la première couche et une seule de la seconde. Full écrit les 16 valeurs de chaque couche. Testée isolément, la première couche était exacte. Voici la lecture d’un poids.

```hlsl
uint packed = weights.Load(512*layer + 32*i + 4*(j/2));
return R(f16tof32((packed >> (16*(j%2))) & 65535));
```

À l’octet 260 de t1, le mot `0xBC003C00` contient +1 puis −1, ligne 8, colonnes 2 et 3. Dans les variantes fautives, les 512 vecteurs vérifient y[8] observé = y[8] de référence + 2 × x[3]. On obtient le même résultat en utilisant deux fois +1. L’instruction responsable reste inconnue. Les entrées, produits et sommes sont de petits entiers exactement représentables.

## Expérience sur le pilote

Un programme distinct a exécuté le même DXIL SM 6.6 avant, pendant et après intervention ciblée de Radeon Developer Panel. Avec `dx12/Disable shader compiler optimizations=true`, Full A passe de 1275 à 0 puis 1275 erreurs, Full B de 1316 à 0 puis 1316 et Reduced B de 332 à 0 puis 332. Avec seulement `dx12/Disable floating-point optimizations=true`, Full A conserve 1275 erreurs. Ces observations orientent vers une optimisation du pilote. La passe précise reste inconnue. Une seule carte et une seule version du pilote ont été testées.

Pour répéter ce contrôle, cibler uniquement repro.exe dans Driver Experiments, lancer la commande GPU Reduced B pour chaque réglage, puis recommencer après retrait du réglage. Les scripts ne modifient aucun paramètre du pilote.

## Compilation

Depuis la racine du dépôt dans une invite Visual Studio x64 Native Tools avec le SDK Windows, adapter les chemins des en-têtes Agility SDK 1.621.0 et de DXC compatible SM 6.10. La compilation réutilise les entrées et le runtime Microsoft fournis et préserve prebuilt.

```bat
set "AGILITY_INCLUDE=C:\SDK\Microsoft.Direct3D.D3D12.1.621.0\build\native\include"
set "DXC=C:\SDK\DXC\bin\x64\dxc.exe"
call build.bat
build\run_all.bat gpu 610
```

## Fichiers

- [repro.cpp](repro.cpp) crée le pipeline D3D12 et calcule la référence entière indépendante.
- Full, Reduced et Loop sont les sources HLSL. NoOpt, Strict et SM610 utilisent également Full.
- [build.bat](build.bat) compile et [run_all.bat](run_all.bat) exécute les essais précompilés.
- prebuilt contient l’exécutable x64, les shaders compilés, leurs désassemblages, les entrées et les [conditions du runtime Microsoft](prebuilt/runtime/LICENSE.txt).
- Chaque entrée est en petit-boutiste. t0 commence par 32 biais float32 puis 256 × 16 valeurs float32. t1 commence à l’octet 16512 et contient deux matrices 16 × 16 en binary16 rangées par lignes.
