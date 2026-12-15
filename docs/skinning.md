# Skin deformation

Import `inbetween.skinning`. A `Binding<Domain>` owns a copy of the fitted rest positions, inverse joint frames and normalized sparse weights. The caller supplies one row per vertex. Each influence addresses an existing joint in both frame arrays. Both arrays must use the same joint order, metric space and handedness. Remap axes, limb lengths and joint identities before binding.

```cpp
using namespace ib;
using namespace ib::skinning;
geo::Positions<geo::Body> rest(1), deformed(1);
rest.set({0}, {{0, 0.1, 0}});
rig::Frames bind{{rig::Rigid{}, rig::Rigid{}}};
std::vector<std::vector<Influence>> weights{{{{0}, 0.7}, {{1}, 0.3}}};
Binding<geo::Body> surface(rest, bind, weights);
auto pose = bind;
pose.world[1] = rig::turn(rig::z, {1.2});
surface.deform(pose, deformed);
surface.deform(pose, deformed, Method::linear);
```

A joint transforms a point by its current frame times its inverse bind frame. Linear blending averages transformed positions. Dual quaternion blending aligns quaternion signs with the strongest influence and normalizes the blended rigid motion. A pure twist can collapse a linearly blended ring. Dual quaternions preserve its radius in that example but allow bulging and intersections at large bends. Near a relative half turn the shortest rotation can change branch. The binding carries no frame history.

Run `skinning_test` for normalization, translations, rotated bind poses, half turns, antipodal choices and invalid inputs. Applications must rebuild the binding after changing the mesh or rig. Equal array lengths cannot detect a reordered skeleton.

## Private comparison for #88

The same 181 solver samples at 60 Hz drive two fitted surfaces. The rest-pose mapping, ground patch and weight transfers use offline scripts. The character body has a connected chest, limbs and neck with an open skull boundary. The head remains a separate object. The donor includes overlapping clothing and accessories.

Only the character receives a second pass of local surface smoothing, compression near bent limbs and filtering of correction offsets across samples. This is a pose-specific offline approximation with no conservation of volume. It is excluded from the native deformation kernel. The stroke geometry and camera-dependent fade live in the Blender study. Character geometry, third-party data and sample-specific binding files stay private.
