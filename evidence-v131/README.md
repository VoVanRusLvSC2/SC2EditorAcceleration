# V13.1 isolated Win32 controls

Run bench_v13.cmd then bench_131.py, bench_131_edges.py and bench_131_lists.py with the project Python environment. No Editor, GPU scene or map is involved. Ratios divide medians. Compare All Windows.cmd provides the separate live test.

[Tree samples](trees131.json) use six permutations per configuration. Keys combine row count and control flag (8 Triggers, 0 UI). Arrays follow the shape order below. Each insertion has three interleaved checks. Time includes creation through first selection and confirmation. The subsequent caption eligibility fix extends support to Russian Triggers and ID 18. These timings use English Triggers ID 28 and UI ID 18. Edge checks cover both Triggers IDs and Russian captions.

|Control|Rows|Group × depth|Stock ms|V13 ms|V13.1 ms|Stock / V13.1|V13.1 wins vs V13|
|---|---:|---|---:|---:|---:|---:|---:|
|Triggers|600|1×1|309.79|93.54|67.30|4.60×|6/6|
|Triggers|600|5×1|122.40|80.84|92.07|1.33×|2/6|
|Triggers|600|10×2|113.96|84.76|94.63|1.20×|1/6|
|Triggers|600|20×1|85.57|78.27|81.28|1.05×|3/6|
|Triggers|600|24×2|104.45|97.04|90.13|1.16×|3/6|
|Triggers|600|25×1|76.56|70.63|70.29|1.09×|3/6|
|UI|600|1×1|279.98|98.22|63.70|4.39×|6/6|
|UI|600|5×1|108.32|79.86|66.87|1.62×|5/6|
|UI|600|10×2|100.60|87.52|82.49|1.22×|4/6|
|UI|600|20×1|73.14|77.65|72.56|1.01×|4/6|
|UI|600|24×2|80.97|85.78|90.15|0.90×|3/6|
|UI|600|25×1|80.64|83.52|79.68|1.01×|3/6|
|Triggers|2500|1×1|1377.12|139.32|125.79|10.95×|4/6|
|Triggers|2500|5×1|257.20|96.56|87.23|2.95×|4/6|
|Triggers|2500|10×2|189.07|117.73|106.61|1.77×|4/6|
|Triggers|2500|20×1|124.80|129.48|90.59|1.38×|5/6|
|Triggers|2500|24×2|136.13|143.86|107.86|1.26×|5/6|
|Triggers|2500|25×1|108.35|124.55|128.64|0.84×|3/6|
|UI|2500|1×1|1264.05|141.69|108.25|11.68×|5/6|
|UI|2500|5×1|267.10|98.13|91.49|2.92×|3/6|
|UI|2500|10×2|200.49|105.22|99.05|2.02×|5/6|
|UI|2500|20×1|128.28|140.10|92.98|1.38×|6/6|
|UI|2500|24×2|134.55|143.15|105.14|1.28×|6/6|
|UI|2500|25×1|98.51|103.73|107.35|0.92×|1/6|

Neither policy batches 25×1. The variation there illustrates background noise. Some small nested cases lost time, especially Triggers 5×1 and 10×2.

[Lists](lists131.json) use eight alternating pairs with and without the control extension. These paths already existed in V13. Data checks 8,192 Unicode width requests against an independent control. Cutscenes inserts 8,192 two-column rows, filters, shows the list and verifies the retained items. The actual message distribution in Editor is unknown.

|Workload|Stock ms|V13.1 ms|Ratio|Wins|
|---|---:|---:|---:|---:|
|Data unique labels 256|364.86|20.40|17.89×|8/8|
|Data unique labels 8192|380.33|167.16|2.28×|8/8|
|Cutscenes rows retained 169|285.67|23.41|12.20×|8/8|
|Cutscenes rows retained 8192|141.97|100.93|1.41×|7/8|
