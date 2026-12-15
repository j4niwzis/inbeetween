# Upper body and neck

Import `inbetween.upper_body`. The neutral skeleton uses metres, X forward, Y up, Z right.

```cpp
auto h = ib::rig::human(dimensions, {.36});
ib::upper_body::Surface torso({11, 1}, h);
ib::upper_body::Collar gauge({12, 1}, torso, .004);
ib::geo::Pose<ib::geo::Proxy> skin(torso.rest()), band(gauge.rest());
auto frames = h.rig.forward(controls);
torso.update(h, frames, skin);
gauge.update(skin, band);
```

The optional share sends part of the nod to the lower pivot and the rest to the skull. The default keeps all pitch at the skull. The orientation in the torso frame stays the same for any share. The head origin moves as the lower joint bends. Rebuild cached frame arrays and use named handles after adding the neck joint. Bump the rig revision on old bakes. Rebind after changing dimensions.

The surface connects the chest to the skull attachment in 61 rings of 64 vertices. Sixteen authored sections control the throat, clavicles, nape and shoulder caps. Each side follows its own upper arm socket. The end rings remain attached to the spine and skull respectively. The mesh is open at both ends. Armholes, a welded jaw seam and sliding skin are still outstanding.

The open collar measures clearance. Samples follow local normals with added flare toward the rim. Ease measures the normal offset at the sample, with no minimum distance guarantee elsewhere. There is no fabric solver, thickness or seam joining the shirt in this diagnostic. Use a separate topology key and check intersections after deformation.

Run `upper_body_test` for rest geometry, independent shoulder motion, 61 neck poses, skull orientation, end attachment and invalid inputs. The fixture uses synthetic proportions. The private Blender preview uses baked positions and a material boundary on the torso for readability. Its character assets are excluded from this repository. See #87 for contact and validation work.
