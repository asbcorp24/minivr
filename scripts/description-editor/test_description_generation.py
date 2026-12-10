import json
import unittest
from unittest.mock import patch
from description_generation import generate, SYSTEM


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


if __name__ == "__main__":
    unittest.main()
