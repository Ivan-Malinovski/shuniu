import unittest
import host

class Reports(unittest.TestCase):
    def test_scoped_counts(self):
        rows = [dict(agent=a,agent_status=s,terminal_title='not transmitted') for a,s in
                [('claude','working'),('codex','blocked'),('pi','done'),('other','future')]]
        p = host.report(rows,[1,2],(8,12,255))
        self.assertEqual(p,bytes([72,1,1,4,1,1,1,1,0,1,1,0,0,0,1,1,0,1,0,0,2,8,12,255]))

    def test_absence(self):
        for rows,available in [(None,0),([],1)]:
            p=host.report(rows,[2,1],(0,0,0))
            self.assertEqual((len(p),p[2],p[14],p[20]),(24,available,2,1))

    def test_saturated(self):
        self.assertEqual(host.summary([{'agent_status':'idle'}]*300,0)[0],255)

    def test_native_scope(self):
        import agent_event as ae
        import socket
        events = ae.Events(b'\0')
        with events.sock, socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM) as sock:
            for agent,state in [('claude','working'),('codex','blocked')]:
                sock.sendto(ae.event(agent,state,'test'),events.sock.getsockname())
            p=host.report([], [0,0], [1,2,3],events.poll())
            self.assertEqual((p[3],p[10],p[17]), (0,1,1))
            sock.sendto(ae.event('codex','off','test'),events.sock.getsockname())
            self.assertEqual(len(events.poll()),1)

    def test_bad_provider(self):
        from unittest.mock import patch
        with patch('host.subprocess.check_output', return_value=b'{"terminals":null}'):
            self.assertIsNone(host.core())

    def test_fair_queries(self):
        from unittest.mock import patch
        import json
        def query(args, **kwargs):
            if args[1] == 'ls':
                return json.dumps({'terminals':[{'agent':'x','address':a} for a in ('a','b')]})
            return json.dumps({'status':{'app':args[-1], 'state':'working'}})
        with patch('host.subprocess.check_output', side_effect=query), \
             patch('host.time.monotonic', side_effect=[0,0,2,3,3,5]), \
             patch('host._cursor',0), patch('host._core_cache',{}):
            self.assertEqual([x['agent'] for x in host.core()], ['a'])
            self.assertEqual([x['agent'] for x in host.core()], ['a','b'])

    def test_quick_completion(self):
        import agent_event as ae
        import socket
        from unittest.mock import patch
        events = ae.Events(b'\0')
        with events.sock, socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM) as sock, \
             patch('agent_event.time.monotonic',side_effect=[0,7]):
            for state in ('done','off'):
                sock.sendto(ae.event('codex',state,'test'),events.sock.getsockname())
            self.assertEqual(events.poll()[0]['agent_status'], 'done')
            self.assertEqual(events.poll(), [])

    def test_watch_releases_lock(self):
        from unittest.mock import patch
        import panelctl
        with patch('sys.argv',['panelctl.py','watch']), patch('panelctl.connect') as connect, \
             patch('panelctl.status'), patch('panelctl.time.sleep',side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                panelctl.main()
            connect.return_value.__exit__.assert_called_once_with(None,None,None)
