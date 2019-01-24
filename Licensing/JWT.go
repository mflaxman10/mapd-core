package main

import (
	"C"
)
import (
	"encoding/json"
	"fmt"

	jwt "github.com/dgrijalva/jwt-go"
)

const (
	PublicKey string = `
-----BEGIN PUBLIC KEY-----
MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAyGTp+19TL93fo4B5ROSc
IgqGQXLwtWLK6qn3zWicz/kpoIXaK5HIzGcGFskg1mcqQxV4ayeCiloPG8yUlGGj
GTePd0zgTijSEocmPmvfttQXHq+Flvn+4m5+0X3G/OpwhK1wqgGZbhw9kNeNxcro
Tcz+WPZMD/cLORrnZgh6vEMjEsxSsJcTr4Asv2BQCcadzS/3hDcqaP5yKq0SJvTN
cvwIhWjE93LS+3ilfouiuzj8Sn2GGUT3wm6D8j18ayFjqnk5ybU4fG6SUckfI1/T
RTCa2ZlJxAnqfe3t0Hfic7Llxyu6XR/CGclmj9cSnMCffY8egwBO9CyrZN2e1X8O
fQIDAQAB
-----END PUBLIC KEY-----
`

	// used by Thrift clients to validate server
	ServerPrivateKey string = `
-----BEGIN EC PRIVATE KEY-----
MIHcAgEBBEIBANs5jG+47WCzz9/FQHdKJT6R17XQawAZgUjwixvJyGzZV/UmQ9aS
9YOSswqjJzLkFJ9jFeFNr16qq5MiTuysCb6gBwYFK4EEACOhgYkDgYYABAEfY3p0
0be+Zk8fOhZhQVfYyQs3eczTDUB1PaG698yVZT6pc27hPMVxRA9sin+fiGeUlsyx
Kf6UClPEj13wtITS4ACcYfwSKbPQOjrmkC26dqNSNDWuPuymrolRejnjJpdE5G7u
iVlfxRIsDuCkedtLL98x0DQ7f89tlk0xln1G8SGBbQ==
-----END EC PRIVATE KEY-----
`

//	ServerPublicKey string = `
//-----BEGIN PUBLIC KEY-----
//MIGbMBAGByqGSM49AgEGBSuBBAAjA4GGAAQBH2N6dNG3vmZPHzoWYUFX2MkLN3nM
//0w1AdT2huvfMlWU+qXNu4TzFcUQPbIp/n4hnlJbMsSn+lApTxI9d8LSE0uAAnGH8
//Eimz0Do65pAtunajUjQ1rj7spq6JUXo54yaXRORu7olZX8USLA7gpHnbSy/fMdA0
//O3/PbZZNMZZ9RvEhgW0=
//-----END PUBLIC KEY-----
//`
)

type MapDClaims struct {
	Edition          string `json:"edition"`
	Issuer           string `json:"iss"`
	IsTrial          bool   `json:"is_trial"`
	NumGPUs          int32  `json:"num_gpus"`
	NumNodes         int32  `json:"num_nodes"`
	NotBefore        int64  `json:"nbf"`
	RemindStart      int64  `json:"remind_start"`
	SoftExpiration   int64  `json:"soft_exp"`
	ExpiresAt        int64  `json:"exp"`
	Email            string `json:"email"`
	Company          string `json:"company"`
	Name             string `json:"name"`
	AllowLDAP        bool   `json:"allow_ldap"`
	AllowDistributed bool   `json:"allow_distributed"`
	AllowHA          bool   `json:"allow_ha"`
	AllowRendering   bool   `json:"allow_rendering"`
	ImmerseEdition   string `json:"immerse_edition"`
	Nonce            string `json:"nonce"`
	UserID           string `json:"uid"`
	jwt.StandardClaims
}

func main() {

}

//export ValidateToken
func ValidateToken(Token string) (*C.char, *C.char) {
	ecdsaKey, err := jwt.ParseRSAPublicKeyFromPEM([]byte(PublicKey))
	if err != nil {
		fmt.Printf("Unable to parse RSA public key: %v", err)
	}

	claims := MapDClaims{
		Edition:          "enterprise",
		Issuer:           "MapD",
		IsTrial:          true,
		NumGPUs:          -1,
		ImmerseEdition:   "advanced",
		NumNodes:         1,
		AllowLDAP:        false,
		AllowDistributed: false,
		AllowHA:          false,
		AllowRendering:   true,
		UserID:           "",
	}

	var jwtp jwt.Parser
	jwtp.SkipClaimsValidation = true
	token, err := jwtp.ParseWithClaims(Token, &claims, func(token *jwt.Token) (interface{}, error) {
		return ecdsaKey, nil
	})
	if err != nil {
		return nil, C.CString("Failed to parse key")
	}

	b, _ := json.Marshal(token.Claims)

	_, ok := token.Claims.(*MapDClaims)
	if !ok || !token.Valid {
		return nil, C.CString("Error validating claims: " + err.Error())
	}

	return C.CString(string(b)), nil
}

//export SignToken
func SignToken(Token, Nonce string) (*C.char, *C.char) {
	claims := MapDClaims{}

	// parse the JSON of the claims
	if err := json.Unmarshal([]byte(Token), &claims); err != nil {
		return nil, C.CString("Couldn't parse claims JSON: " + err.Error())
	}

	claims.Nonce = Nonce

	// get the signing alg
	alg := jwt.GetSigningMethod("ES512")
	if alg == nil {
		return nil, C.CString("Couldn't find signing method: ES512")
	}

	// create a new token
	token := jwt.NewWithClaims(alg, claims)

	key, err := jwt.ParseECPrivateKeyFromPEM([]byte(ServerPrivateKey))
	if err != nil {
		return nil, C.CString(err.Error())
	}

	var lic string
	if out, err := token.SignedString(key); err == nil {
		lic = out
	} else {
		return nil, C.CString("Error signing token: " + err.Error())
	}

	return C.CString(lic), nil
}
