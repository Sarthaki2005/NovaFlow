
import json
import matplotlib.pyplot as plt

# Read Google Benchmark JSON
with open("imbalanced_results.json", "r") as file:
    results = json.load(file)

name_map = {
    "BM_Sequential_Imbalanced": "Sequential",
    "BM_GlobalQueue_Imbalanced": "Global Queue",
    "BM_WorkStealing_Imbalanced": "Work Stealing",
    "BM_OpenMP_Static_Imbalanced": "OpenMP Static",
    "BM_OpenMP_Dynamic_Imbalanced": "OpenMP Dynamic"
}

times = {}

for item in results["benchmarks"]:

    # Select median aggregate results
    if item.get("aggregate_name") != "median":
        continue

    # Extract the original benchmark name
    benchmark_name = item["name"].split("/")[0]

    if benchmark_name in name_map:
        label = name_map[benchmark_name]

        # Convert nanoseconds to milliseconds
        times[label] = item["real_time"] 

# Check whether all benchmarks were found
labels = list(name_map.values())

missing = [label for label in labels if label not in times]

if missing:
    print("Missing benchmarks:", missing)
    print("Available benchmark entries:")
    for item in results["benchmarks"]:
        print(item.get("name"), item.get("aggregate_name"))
    raise ValueError("Could not find all median results.")

values = [times[label] for label in labels]

# Plot
plt.figure(figsize=(11, 6))

bars = plt.bar(labels, values)

plt.title("Imbalanced Workload Performance Comparison")
plt.xlabel("Implementation")
plt.ylabel("Execution Time (ms)")
plt.xticks(rotation=15)
plt.grid(axis="y", linestyle="--", alpha=0.4)

# Add values above bars
for bar, value in zip(bars, values):
    plt.text(
        bar.get_x() + bar.get_width() / 2,
        bar.get_height(),
        f"{value:.2f} ms",
        ha="center",
        va="bottom"
    )

plt.tight_layout()
plt.savefig("imbalanced_comparison.png", dpi=300)
plt.show()

print("\nMedian execution times:")
for label, value in zip(labels, values):
    print(f"{label}: {value:.2f} ms")

print("\nGraph saved as imbalanced_comparison.png")
