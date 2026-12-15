# Registering the lower limb

[Stage 5](animation.md#stage-5) starts with a comparison of two versions of one OpenSim model. The markers agree, yet the femoral knee socket moves **4.072 mm**. A joint law and its sockets need to come from the same model revision. This study concerns rest frames only. It makes no prediction about the accuracy of a moving knee.

## Inputs and distribution

Both upstream files come from [opensim-org/opensim-models at d9b05d470b1a481c222372c85b75772faf8f7792](https://github.com/opensim-org/opensim-models/tree/d9b05d470b1a481c222372c85b75772faf8f7792/Models/Rajagopal). The [model notes](https://github.com/opensim-org/opensim-models/blob/d9b05d470b1a481c222372c85b75772faf8f7792/Models/Rajagopal/README.txt) describe the common origin, modifications and citations. Both XML documents declare metres. They use right-handed body frames. The [OpenSim ground convention](https://opensimconfluence.atlassian.net/wiki/spaces/OpenSim/pages/53089978/Coordinate%2BSystems) has X forward, Y up and Z right. The measurements below stay in each body's local basis.

| Input | Credit and changes upstream | Evidence and project distribution decision |
| --- | --- | --- |
| [Rajagopal2016.osim](https://github.com/opensim-org/opensim-models/blob/d9b05d470b1a481c222372c85b75772faf8f7792/Models/Rajagopal/Rajagopal2016.osim) | [Rajagopal, Dembia, DeMers, Delp, Hicks and Delp (2016)](https://doi.org/10.1109/TBME.2016.2586891). Updated XML and muscle damping in the upstream example. | The pinned README and model credits supply attribution. I could not verify redistribution terms for this copy there. Local evaluation only. |
| [RajagopalLaiUhlrich2023.osim](https://github.com/opensim-org/opensim-models/blob/d9b05d470b1a481c222372c85b75772faf8f7792/Models/Rajagopal/RajagopalLaiUhlrich2023.osim) | Rajagopal et al., [Lai, Arnold and Wakeling (2017)](https://doi.org/10.1007/s10439-017-1920-7) and [Uhlrich et al. (2022)](https://doi.org/10.1038/s41598-022-13386-9). Changes include deep flexion and muscle paths. | The pinned README and XML credits likewise leave redistribution of this variant unverified. Local evaluation only. |
| [Synthetic fixture](../tests/atlas.cc) | Authored in this repository. Independent asymmetric landmarks in mm, right-handed axes, test triangle and arbitrary segment lengths in m. | AGPL-3.0-only per file header. Included with the tests. |

Neither external file is changed. The offline adapter checks the SHA-256 digests in [compare.py](../tools/atlas/compare.py) before parsing. It extracts matching labels and coordinates into memory and pipes them to the native test tool. Keep XML, extracted coordinates and external meshes outside source and release bundles. The study checks geometry references, parent frames and scales only. It never loads external VTP files.

## Reproduce

Run the synthetic test without external data on native or WebAssembly. For the optional native comparison place the two pinned XML files under the ignored directory `build/atlas-input` with their original names.

```sh
cmake --build build/desktop --target atlas_test atlas_report
ctest --test-dir build/desktop -R '^atlas$' --output-on-failure
python3 tools/atlas/compare.py build/desktop/atlas_report build/atlas-input
```

## Method and measurements

The adapter matches body and side, then exact names within the body. It checks each path point against its owning muscle. The pelvis includes left and right attachments. The leg uses the right side. The foot subset is the calcaneus body. Talus and toes have separate body frames outside this fit.

`atlas::align` takes corresponding points in metres. Convert units and coordinate conventions with `geo::Frame` first. The solver centres both point clouds and uses a 3 × 3 SVD to minimize squared distances under a proper rotation and translation. Duplicate IDs, side conflicts and unresolved rotations fail. The ratio of the second singular value to the first describes the spread available to resolve twist. It is a conditioning indicator, not a statistical confidence interval. A small residual alone cannot detect mislabeled or biased landmarks.

The adapter uses all body markers except on the patella, which has none. There it uses the fixed points `vaslat_r-P3`, `vasmed_r-P3` and `recfem_r-P4`. Those three points are excluded from the path check. Each socket is identified by its joint and owning body. The adapter verifies equal local orientations and the native tool checks that the fitted rotation preserves the common basis.

| Body | Fit count | Second / first | Held-out path count | Path RMS / max (mm) | Socket count | Socket RMS / max (mm) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| pelvis | 4 | 0.7382 | 62 | 10.202 / 30.065 | 4 | 0 / 0 |
| femur_r | 6 | 0.0803 | 32 | 4.514 / 14.245 | 3 | 2.351 / 4.072 |
| tibia_r | 7 | 0.0519 | 37 | 2.617 / 11.000 | 2 | 0 / 0 |
| patella_r | 3 | 0.4289 | 6 | 0 / 0 | 1 | 0 / 0 |
| calcn_r | 3 | 0.1479 | 23 | 0 / 0 | 2 | 0 / 0 |

All 23 fitted points agree to within 0.000001 mm. Shared ancestry explains the agreement. The independent synthetic test exercises a nonidentity transform, mesh positions, normals, winding, out-of-fit error, noise, reflection and degenerate inputs. The largest observed socket difference is at `walker_knee_r` on the femur. Differences in the 160 other path points describe changes between model versions.

No duplicate labels occurred. Three unmatched femoral names on each side of the comparison have plausible but unverified aliases. The 2016 names `glmed1_r-P2`, `glmed2_r-P2` and `glmed3_r-P2` gain a trailing `_0` in the candidate 2023 labels. The adapter leaves these out. The eight shared mesh references cover pelvis halves and sacrum, femur, tibia and fibula, patella and hindfoot.

## Character lengths

`Segment::bind` stores a fraction along the proximal-to-distal socket axis plus a perpendicular offset in local metres. Fractions may lie outside the segment. `Leg::resized` takes two absolute lengths. Resolve previously bound points in the resized segments with the same basis. This preserves the transverse offsets by design.

The 2016 femur socket distance changed from 408.049 to 448.854 mm (+10%) and the tibia from 396.473 to 376.649 mm (−5%). Rebinding the 69 matched path points after the change recovered their fractions within 3e−16 and offsets within 6e−17 m in the native run. This measures a numerical round trip. It does not validate the physiology of the new proportions.

Further work covers [independent surfaces and uncertainty](https://github.com/j4niwzis/inbeetween/issues/69), [model-specific paths and joint conventions](https://github.com/j4niwzis/inbeetween/issues/70) and [propagation into child frames, mass, bindings and collisions](https://github.com/j4niwzis/inbeetween/issues/71).
