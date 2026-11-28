#### Introduction

A progressive photon mapping implementation following the paper "Progressive Photon Mapping: A Probabilistic Approach" by Claude Knaus and Matthias Zwicker.

The search for photons within a radius are done using a k-d tree.

#### Dependencies

- C++20

#### Renders

All renders are done in roughly the same time, with a path length of 5 in either direction.

The sphere is not part of the Cornell Box. It was added to show refracted caustics (the dielectric material does not reflect any rays).

Progressive photon-mapping (2048 spp, 160k global photons), with initial search radius of 0.8% of scene radius (alpha 0.75). And path trace (4096 samples per pixel and next event estimation).

![PPM APA](/image/ppm_apa.png)
![Path trace](/image/pt.png)

Progressive photon-mapping. And low importance photon-mapping (1024 spp, 160k global photons, 8 nearest points).

![PPM APA](/image/ppm_apa.png)
![PM low](/image/pm_low.png)
