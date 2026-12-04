"""Opens a transaction, writes, and dies: the host must roll back and restart it (three times a minute)."""
import os, time
from qet_addon import Addon
a = Addon()
flag = os.path.join(os.environ["QET_ITEST_OUT"], "go-crasher")
while not os.path.exists(flag):
    time.sleep(0.1)
with open(os.path.join(os.environ["QET_ITEST_OUT"], "crasher-starts.txt"), "a") as f:
    f.write("start\n")
a.client.request("transaction.begin", {"title": "crash"})
a.api.addText(0, "CRASH-TX", 50.0, 50.0)
time.sleep(0.3)
os._exit(3)
