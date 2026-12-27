#!/usr/bin/env python3
"""Tests for what measure_times.py publishes.  Usage: python3 tools/test_measure_times.py

The measuring itself needs a window: build.yml runs it whole."""

import sys
import unittest

sys.dont_write_bytecode = True  # leave no tools/__pycache__ behind
from measure_times import Size, page, summary

MACHINE = {"Processor": "a test"}


def size(name, save, check=0.1):
    return Size(name=name, lines=5106, modules=10, persists=5, save=save, cold=[0.3, 0.4, 0.9],
                check=[check])


class Page(unittest.TestCase):
    def test_a_size_shows_the_median_and_the_range(self):
        text = page([size("Small game", [0.21, 0.19, 0.35])], MACHINE)
        self.assertIn("| Small game | 5,106 | 10 | 5 | 210 ms (190 to 350) "
                      "| 400 ms (300 to 900) | 100 ms (100 to 100) |", text)

    def test_all_in_time(self):
        text = page([size("Small game", [0.999])], MACHINE)
        self.assertIn("All three sizes meet the target", text)
        self.assertNotIn("misses", text)

    def test_a_miss_says_by_how_much_and_which_step(self):
        text = page([size("Single file", [0.2]), size("Substantial", [1.4], check=0.9)], MACHINE)
        self.assertIn("**Substantial misses the target by 400 ms.** The longest step is "
                      "reading and checking, about 900 ms.", text)
        self.assertNotIn("Single file misses", text)
        self.assertNotIn("meet the target", text)

    def test_a_miss_that_is_not_the_checks(self):
        text = page([size("Substantial", [2.0], check=0.1)], MACHINE)
        self.assertIn("The longest step is "
                      "compiling, swapping and drawing, about 1,800 ms.", text)

    def test_the_steps_come_from_the_fastest_runs(self):
        """The others are the same work, interrupted: 220 ms are 100 of noticing and 90 of
        checking, however long the slow runs of either were."""
        busy = size("Small game", [0.22, 0.4, 0.5])._replace(check=[0.09, 0.45, 0.45])
        self.assertIn("| Small game | 100 ms | 90 ms | 30 ms |", page([busy], MACHINE))

    def test_it_says_what_was_left_out_and_on_what_machine(self):
        text = page([size("Small game", [0.2])], MACHINE)
        self.assertIn("without the C library", text)
        self.assertIn("- Processor: a test", text)

    def test_the_summary_has_nine_numbers(self):
        text = summary([size(name, [0.21]) for name in ("a", "b", "c")])
        self.assertEqual(text.count(" ms"), 9)


if __name__ == "__main__":
    unittest.main()
