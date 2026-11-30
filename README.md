# InvisiSpeech: Making Silent Speech Invisible through a Miniature Intraoral Sensor

## Abstract

InvisiSpeech is a wireless intraoral interface for silent speech. A tooth-coupled voice pickup unit senses subtle articulatory vibrations. A custom flexible PCB streams the signal over Bluetooth Low Energy, and a 3D-printed dental brace holds the electronics in place.

[Read the InvisiSpeech paper (UIST 2026)](https://doi.org/10.1145/3830398.3830550)

## Contents

| Directory | Files |
| --- | --- |
| [`pcb/`](pcb/) | Flexible PCB project, schematic, bill of materials, and fabrication outputs |
| [`brace/`](brace/) | Dental brace CAD and 3D-print exports |

The PCB design files are available in [`pcb/`](pcb/). The brace design files are available in [`brace/`](brace/).

## Hardware Setup

Section 4.2 of the [paper](https://doi.org/10.1145/3830398.3830550) describes the reference prototype. Figure 4 shows the brace geometry and PCB layout, Figure 5 documents prototype assembly, and Appendix A.2 gives the component cost breakdown.

## License

[Creative Commons Attribution-NonCommercial-NoDerivatives 4.0 International](LICENSE)

## 🖋️ Citation

Please cite the InvisiSpeech paper if you use this work in your research.

```bibtex
@inproceedings{10.1145/3830398.3830550,
  author    = {Jiang, Yijing and Lu, Taiting and Demirel, Berken Utku and
               Li, Zhipeng and Gowda, Mahanth and Wessely, Michael and Holz, Christian},
  title     = {{InvisiSpeech}: Making Silent Speech Invisible through a Miniature Intraoral Sensor},
  booktitle = {The 39th Annual ACM Symposium on User Interface Software and Technology},
  year      = {2026},
  isbn      = {9798400728563},
  publisher = {Association for Computing Machinery},
  address   = {New York, NY, USA},
  location  = {Detroit, MI, USA},
  numpages  = {14},
  series    = {UIST '26},
  doi       = {10.1145/3830398.3830550},
  url       = {https://doi.org/10.1145/3830398.3830550}
}
```
