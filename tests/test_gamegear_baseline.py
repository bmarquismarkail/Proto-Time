#!/usr/bin/env python3
"""Evidence classification must not turn missing or incomplete runs into passes."""
import importlib.util
import json
import tempfile
from pathlib import Path
import unittest
from unittest import mock
import wave

spec = importlib.util.spec_from_file_location('baseline', Path(__file__).resolve().parents[1] / 'tools/gamegear_baseline.py')
b = importlib.util.module_from_spec(spec)
spec.loader.exec_module(b)

spec = importlib.util.spec_from_file_location('reference', b.ROOT / 'tools/gamegear_reference.py')
ref = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ref)

SINKS = {'exit_code': 0, 'stdout': json.dumps([{'name': 'selected', 'index': 0}])}


def write_wav(path, seconds=12, channels=2, rate=48000):
    with wave.open(str(path), 'wb') as wav:
        wav.setnchannels(channels)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(bytes(seconds * rate * channels * 2))


def samples(speeds):
    cycles = 0
    result = []
    for seconds, speed in enumerate(speeds):
        cycles += int(speed * b.CLOCK_HZ)
        result.append(dict(host_elapsed_ns=seconds * 10**9, emulated_cycles=cycles))
    return result


class Classification(unittest.TestCase):
    def test_incomplete_and_missing_never_pass(self):
        for rows in ([], samples([1] * 20)):
            result = b.summarize(rows, 10, False)
            self.assertNotIn('pass', result['statuses'].values())

    def test_warmup_excluded_and_interval_not_lifetime_speed(self):
        rows = samples([.2] * 11 + [1] * 10)
        result = b.summarize(rows, 10, True)
        self.assertEqual(result['statuses']['timing'], 'pass')
        self.assertAlmostEqual(result['median_speed'], 1, places=5)
        self.assertEqual(result['statuses']['audio'], 'unverified')

    def test_sustained_slow_and_isolated_jitter(self):
        self.assertEqual(b.summarize(samples([1] * 12 + [.8] * 3), 10, True)['statuses']['timing'], 'fail')
        result = b.summarize(samples([1] * 12 + [.8, 1, 1]), 10, True)
        self.assertEqual(result['outside_speed_band_count'], 1)
        self.assertFalse(result['sustained_outside_speed_band'])

    def test_underrun_overrides_good_speed(self):
        rows = samples([1] * 20)
        rows[-1]['audio'] = {'underruns_after_priming': 1, 'silence_samples_after_priming': 512}
        self.assertEqual(b.summarize(rows, 10, True)['statuses']['audio'], 'fail')

    def test_startup_loss_remains_failure_with_zero_steady_increment(self):
        rows = samples([1] * 20)
        for row in rows: row['audio'] = {'underruns_after_priming': 1}
        result = b.summarize(rows, 10, True)
        self.assertEqual(result['statuses']['audio'], 'fail')
        self.assertEqual(result['loss_by_phase']['audio.underruns_after_priming']['after_startup_increment'], 0)

    def test_rom_hash_and_sega_header(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'test.gg'
            data = bytearray(8192)
            data[0x1ff0:0x1ff8] = b'TMR SEGA'; data[-1] = 0x5a
            path.write_bytes(data)
            identity = b.rom_identity(path)
            self.assertEqual(identity['sega_headers'][0]['region_code'], 5)
            before = identity['sha256']; data[0] = 1; path.write_bytes(data)
            self.assertNotEqual(before, b.rom_identity(path)['sha256'])

    def test_fallback_missing_capture_and_early_exit_cannot_complete(self):
        with tempfile.TemporaryDirectory() as tmp:
            png = Path(tmp) / 'title.png'; png.write_bytes(b'checkpoint')
            recording = Path(tmp) / 'device-monitor.wav'
            meta = dict(window_id=7, device_stream=[{'sink': 0}], reached_duration=True, exit_code=0,
                        environment={'PULSE_SINK': 'selected'}, duration_seconds=12,
                        recorder_exit_code=255, recorder_interrupted=True,
                        case={'checkpoints': [{'name': 'title', 'at': 8}]},
                        checkpoints=[dict(name='title', path=str(png), capture={'exit_code': 0})])
            rows = [dict(host_elapsed_ns=12 * 10**9, audio={'drain': {'callback_count': 10}},
                         video={'frames_presented': 10})]
            log = 'Audio output: SDL2 audio output module'

            def assess(**changes):
                return b.assess_run(meta | changes, rows, [], log, recording, SINKS)

            self.assertTrue(assess()['emulator_complete'])
            self.assertFalse(assess()['complete'])
            write_wav(recording)
            self.assertTrue(assess()['complete'])
            self.assertFalse(assess(exit_code=1)['complete'])
            self.assertFalse(assess(recorder_interrupted=False)['complete'])
            self.assertFalse(assess(recorder_exit_code=1)['complete'])
            self.assertFalse(assess(environment={'PULSE_SINK': ''})['complete'])
            self.assertFalse(assess(device_stream=[{'sink': 1}])['complete'])
            self.assertFalse(assess(device_route_checks=[{'sinks': [0]}, {'sinks': [1]}])['complete'])
            self.assertFalse(assess(device_route_checks=[{'sinks': []}])['complete'])
            png.unlink()
            self.assertFalse(assess()['complete'])
            log = 'continuing headless'
            self.assertFalse(assess()['live_device_evidence'])

    def test_unusable_or_short_recording_rejects_even_successful_exit(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'device-monitor.wav'
            meta = dict(device_stream=[{'sink': 0}], environment={'PULSE_SINK': 'selected'},
                        duration_seconds=12, recorder_exit_code=0)
            for options in (dict(seconds=0), dict(seconds=1), dict(channels=1), dict(rate=44100)):
                with self.subTest(options=options):
                    write_wav(path, **options)
                    self.assertFalse(b.assess_audio_capture(meta, path, SINKS)['audio_capture_complete'])
            write_wav(path)
            self.assertTrue(b.assess_audio_capture(meta, path, SINKS)['audio_capture_complete'])
            for data in (path.read_bytes()[:-1], b'', b'not a wav'):
                path.write_bytes(data)
                self.assertIsNone(b.recording_seconds(path))

    def test_window_properties_cannot_substitute_for_server_ownership(self):
        window = b.XWindow.__new__(b.XWindow)
        window.display = None
        window.x = mock.Mock()
        window.x.XQueryTree.return_value = 0
        window.has_emulator_properties = mock.Mock(return_value=True)
        for owner in (None, -1, 99, 42):
            with self.subTest(owner=owner):
                window.owner_pid = mock.Mock(return_value=owner)
                self.assertEqual(window.find(pid=42, window=7), 7 if owner == 42 else None)

    def test_soaks_only_matrix_excludes_ineligible_cases(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp)
            result = dict(case_id='soak', complete=True, statuses=dict(
                rendering='unverified', audio='fail', input='unverified', timing='pass'))
            b.write_matrix(output, dict(commit='test', kind='baseline', protocol='soaks-only',
                status='collected', parameters={'soaks_only': True}, results=[result],
                cases=[{'id': 'ordinary'}, {'id': 'soak', 'soak': True}]))
            matrix = (output / 'matrix.md').read_text()
            self.assertNotIn('0/0', matrix)
            self.assertIn('| soak | 1/1 | 1 | unverified | fail | unverified | pass |', matrix)

    def test_targeted_comparison_requires_matching_completed_measurement(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            folder = root / 'game-2'
            folder.mkdir()
            game = dict(id='game', sha256='abc', inputs=[], checkpoints=[dict(name='start', at=3)])
            meta = dict(case=game | {'identity': {'sha256': 'abc'}}, duration_seconds=12, warmup_seconds=10,
                        window_id=7, reached_duration=True, exit_code=0,
                        checkpoints=[dict(name='start', capture={'exit_code': 0})],
                        device_stream=[{'sink': 0}], environment={'PULSE_SINK': 'selected'}, recorder_exit_code=0)
            result = dict(case_id='game', run='2', complete=True, sample_count=1)
            (folder / 'start.png').write_bytes(b'checkpoint')
            (folder / 'process.log').write_text('Audio output: SDL2 audio output module')
            row = dict(host_elapsed_ns=12 * 10**9, audio={'drain': {'callback_count': 10}}, video={'frames_presented': 10})
            (folder / 'diagnostics.jsonl').write_text(json.dumps(row) + '\n')
            b.write_json(folder / 'result.json', result)
            b.write_json(folder / 'metadata.json', meta)
            write_wav(folder / 'device-monitor.wav')
            session = dict(kind='baseline', commit='test', status='interrupted', sinks=SINKS, results=[result])
            runs = [(game, '1', 12)]
            matches = b.match_baseline_runs(root, session, runs)
            self.assertEqual(matches['game-1']['run'], '2')
            self.assertEqual(matches['game-1']['result_sha256'], b.sha(folder / 'result.json'))
            for change in (dict(status='prepared'), dict(kind='candidate'), dict(results=[]),
                           dict(results=[result | {'complete': False}])):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    b.match_baseline_runs(root, session | change, runs)
            for requested in (runs + [(game, '2', 12)], [(game, 'soak', 600)], [(game, '1', 60)],
                              [(game | {'sha256': 'other'}, '1', 12)], [(game | {'checkpoints': []}, '1', 12)],
                              [(game | {'inputs': [dict(at=2, key='x', hold=.2)]}, '1', 12)]):
                with self.subTest(requested=requested), self.assertRaises(ValueError):
                    b.match_baseline_runs(root, session, requested)
            write_wav(folder / 'device-monitor.wav', seconds=1)
            with self.assertRaises(ValueError):
                b.match_baseline_runs(root, session, runs)
            write_wav(folder / 'device-monitor.wav')
            (folder / 'diagnostics.jsonl').unlink()
            with self.assertRaises(ValueError):
                b.match_baseline_runs(root, session, runs)

    def test_reference_reports_checkpoint_before_first_frame(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            rom = root / 'test.gg'
            rom.write_bytes(bytes(8192))
            case = dict(rom=str(rom), sha256=b.sha(rom), inputs=[],
                        checkpoints=[dict(name='early', at=0), dict(name='late', at=1)])
            lib = mock.MagicMock()

            def info(ptr):
                ptr._obj.name, ptr._obj.version = b'test', b'1'

            def timing(ptr):
                ptr._obj.timing.fps, ptr._obj.timing.sample_rate = 2, 48000

            def frame():
                if lib.retro_run.call_count > 1:
                    lib.retro_set_video_refresh.call_args.args[0](ref.C.create_string_buffer(2), 1, 1, 2)

            lib.retro_get_system_info.side_effect = info
            lib.retro_get_system_av_info.side_effect = timing
            lib.retro_run.side_effect = frame
            with mock.patch.object(ref.C, 'CDLL', return_value=lib):
                out = root / 'partial'
                self.assertEqual(ref.run(rom, case, out), 1)
                report = json.loads((out / 'result.json').read_text())
                self.assertEqual(report['status'], 'incomplete')
                self.assertEqual(report['missing_checkpoints'], ['early'])
                self.assertTrue((out / 'late.png').is_file())
                self.assertEqual(ref.run(rom, case, root / 'full'), 0)

    def test_delivery_without_guest_indicators_is_not_input_acceptance(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest('Optional Pillow indicator analysis unavailable')
        with tempfile.TemporaryDirectory() as tmp:
            neutral = Path(tmp) / 'neutral.png'
            Image.new('RGB', (160, 144), 'white').save(neutral)
            captures = [dict(name=name + '-' + phase, path=str(neutral))
                        for name in ('up', 'down', 'left', 'right', 'button1', 'button2', 'start')
                        for phase in ('down', 'released')]
            meta = {'case': {'id': 'buttons'}, 'checkpoints': captures}
            self.assertEqual(b.check_button_images(meta)['status'], 'fail')
            meta['checkpoints'] = []
            self.assertEqual(b.check_button_images(meta)['status'], 'unverified')

    def test_soak_keeps_game_admission_without_blind_directional_movement(self):
        case = {'inputs': [{'at': 12, 'key': 'Return', 'hold': .2},
                           {'at': 40, 'key': 'Right', 'hold': 4}], 'checkpoints': []}
        soak = b.prepare_case(case, 600, 'soak')
        self.assertTrue(any(e['key'] == 'Return' for e in soak['inputs']))
        self.assertFalse(any(e['key'] in ('Left', 'Right', 'Up', 'Down') for e in soak['inputs']))
        self.assertTrue(any(e['key'] == 'x' and e['at'] > 120 for e in soak['inputs']))
        self.assertEqual(case['inputs'][1]['key'], 'Right')
        self.assertIn({'at': 595, 'name': 'soak-final'}, soak['checkpoints'])

    def test_corrupt_diagnostics_preserved_as_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'samples.jsonl'
            path.write_text('{"emulated_cycles": 1}\npartial')
            rows, errors = b.read_samples(path)
            self.assertEqual(len(rows), 1)
            self.assertEqual(len(errors), 1)
            self.assertIn('partial', path.read_text())


if __name__ == '__main__': unittest.main()
