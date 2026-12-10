import json
import unittest
from unittest.mock import patch
from description_generation import generate, SYSTEM, panorama_topic, batch_generate


class GenerationTests(unittest.TestCase):
    @patch("description_generation.urllib.request.urlopen")
    def test_custom_prompt_and_length(self, urlopen):
        urlopen.return_value.__enter__.return_value = [
            b'{"message":{"content":"Hello"},"done":false}',
            b'{"done":true}',
        ]
        events = []
        result = generate("http://localhost:11434", "model", "Title", "Topic",
                          lambda k, v: events.append((k,v)), "Custom prompt", 3500)
        request = urlopen.call_args.args[0]
        payload = json.loads(request.data)
        self.assertEqual(payload["messages"][0]["content"], "Custom prompt")
        self.assertIn("3500", payload["messages"][1]["content"])
        self.assertNotIn("2000", payload["messages"][1]["content"])
        self.assertEqual(result, "Hello")
        self.assertEqual(urlopen.call_count, 1)
        self.assertGreater(payload["options"]["num_predict"], 1800)

    def test_default_prompt_has_no_fixed_length(self):
        self.assertNotIn("2000", SYSTEM)


class BatchTests(unittest.TestCase):
    def test_topics(self):
        self.assertEqual(panorama_topic("Юпитер", "Газовый гигант", "manual", True), "Юпитер\nГазовый гигант")
        self.assertEqual(panorama_topic("Юпитер", None, "", True), "Юпитер")
        self.assertEqual(panorama_topic("Юпитер", "old", "manual", False), "manual")

    def test_batch_continues_and_keeps_failed_save_draft(self):
        rows=[{"id":i,"title":str(i)} for i in range(3)]
        events=[]
        def save(row,text):
            if row["id"]==1: raise RuntimeError("conflict")
            return row
        counts=batch_generate(rows,lambda r:"text "+r["title"],save,lambda k,v:events.append((k,v)),lambda:False)
        self.assertEqual(counts,(3,2,1))
        self.assertIn(("batch_draft",(1,"text 1")),events)
        self.assertEqual([v["id"] for k,v in events if k=="batch_saved"],[0,2])

    def test_cancel_prevents_next_save(self):
        events=[]
        stopped=[False]
        def generate_one(row):
            stopped[0]=True
            return "draft"
        counts=batch_generate([{"id":1,"title":"A"},{"id":2,"title":"B"}],generate_one,lambda r,t:self.fail("must not save"),lambda k,v:events.append((k,v)),lambda:stopped[0])
        self.assertEqual(counts,(1,0,0))
        self.assertIn(("batch_draft",(1,"draft")),events)


if __name__ == "__main__":
    unittest.main()
