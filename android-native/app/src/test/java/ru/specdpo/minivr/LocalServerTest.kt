package ru.specdpo.minivr
import org.junit.Assert.*
import org.junit.Test
import java.net.URL
class LocalServerTest {
 @Test fun acceptsLocalNamesAndPorts(){
  assertEquals("http://minivr.local:8080",LocalServer.normalize("minivr.local:8080/"))
  assertEquals("http://minivr.local",LocalServer.normalize("http://minivr.local"))
  assertTrue(LocalServer.local("https://minivr.local"))
  assertTrue(LocalServer.allowed(URL("http://minivr.local:8080/uploads/a.jpg")))
  assertFalse(LocalServer.sameOrigin(URL("http://minivr.local:8080"),URL("http://minivr.local:80")))
 }
 @Test fun rejectsPublicHttpAndCredentials(){
  for(value in listOf("http://example.org","http://minivr.local.example.org","http://user@minivr.local","http://minivr.local/path")){
   assertTrue(value,runCatching{LocalServer.normalize(value)}.isFailure)
  }
  assertEquals("http://192.168.1.100:8080",LocalServer.normalize("192.168.1.100:8080"))
  assertEquals("https://vr.specdpo.ru",LocalServer.normalize("https://vr.specdpo.ru"))
 }
}
