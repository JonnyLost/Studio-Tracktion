# JABB6 — native library assembly

Accepts only the complete JABB5.1 Standard bank review (343 programs, 57,615 regions, 5,545 referenced WAV paths, no blocked or unprocessed programs). The selected full conversion receipt and all matching sibling conversion receipts must match the review's recorded fingerprints. Each of the 5,707 source inventory entries must be accounted for by the batch and individual receipts.

In Studio, open Import Instruments > Assemble Native Garritan Library. Select the original JABB5.1 Translation Report.xml inside the review folder, then JABB Converted, the same main conversion JSON used for translation, and a separate library parent folder. Leave all companion conversion receipts alongside that JSON. Assembly verifies candidate and recording checksums, preserves PCM layout and source identity, copies each referenced recording separately, rewrites relative sample paths, and reopens every preset. No sample deduplication or new sampler is introduced. Original media and review files are unchanged. No proprietary media is included in the application build.

Register the resulting Garritan Jazz and Big Band 3 folder (not its Samples subfolder) in Sample Library Manager via Add folder. The browser exposes a dedicated library filter and preserves the hierarchy including Lite programs. Musical audition is still required locally.
