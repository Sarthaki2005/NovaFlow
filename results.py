
import json
import matplotlib.pyplot as plt

# Read Google Benchmark JSON output
with open("results.json", "r") as file:
    results = json.load(file)

benchmarks = results["benchmarks"]

# Extract median execution times
global_queue = None
work_stealing = None

for item in benchmarks:
    name = item["name"]

    if "median" not in name:
        continue

    if "BM_GlobalQueue_MicroTasks" in name:
        global_queue = item["real_time"]

    elif "BM_WorkStealing_MicroTasks" in name:
        work_stealing = item["real_time"]

if global_queue is None or work_stealing is None:
    raise ValueError("Could not find both median benchmark results.")

labels = ["Global Queue", "Work Stealing"]
times = [global_queue, work_stealing]

# Draw bar graph
plt.figure(figsize=(8, 5))
bars = plt.bar(labels, times)

plt.title("Microtask Scheduling Performance")
plt.ylabel("Execution Time (ms)")
plt.xlabel("Thread Pool Implementation")

# Add values above bars
for bar, value in zip(bars, times):
    plt.text(
        bar.get_x() + bar.get_width() / 2,
        bar.get_height(),
        f"{value:.2f} ms",
        ha="center",
        va="bottom"
    )

plt.tight_layout()
plt.savefig("microtask_comparison.png", dpi=300)
plt.show()
