import unittest
from unittest.mock import Mock
from site_auth import login_admin

class LoginTests(unittest.TestCase):
    def session(self, status=302, location="/account.php"):
        s=Mock()
        s.get.return_value=Mock(status_code=200,text='<input type="hidden" name="csrf" value="test-token">')
        s.post.return_value=Mock(status_code=status,headers={"Location":location})
        return s
    def test_csrf(self):
        s=self.session()
        login_admin(s,"https://example.org","admin","password")
        s.post.assert_called_once_with("https://example.org/login.php",data={"user":"admin","pass":"password","csrf":"test-token"},timeout=30,allow_redirects=False)
    def test_bad_credentials(self):
        with self.assertRaises(RuntimeError):login_admin(self.session(200),"https://example.org","admin","bad")
    def test_redirect(self):
        with self.assertRaises(RuntimeError):login_admin(self.session(302,"https://elsewhere.example/account.php"),"https://example.org","admin","password")
    def test_missing_csrf(self):
        s=self.session();s.get.return_value.text="<html></html>"
        with self.assertRaises(RuntimeError):login_admin(s,"https://example.org","admin","password")
        s.post.assert_not_called()

if __name__=="__main__":unittest.main()
