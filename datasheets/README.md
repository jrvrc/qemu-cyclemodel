# datasheets/

Text extracted from vendor documents for the `datasheet2timing` agent (`agents.md`). The extracts are not shipped because the documents are the vendors' copyright.

To recreate the one used in the experiments, obtain the Arm Cortex-M3 Technical Reference Manual (ARM DDI 0337H, r2p0) and run

```bash
venv/bin/python scripts/extract_pages.py DDI0337H_cortex_m3_r2p0_trm.pdf 32 37 datasheets/DDI0337H_section_3_3.txt
```

(PDF pages 32 to 37 are section 3.3 "Instruction set summary": Table 3-1 and "Load/store timings".)
