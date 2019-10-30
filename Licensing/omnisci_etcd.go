// The code that implements the new distributed functinality
package main

// extern void etcd_onLeader_thunk(void* self);
// extern void etcd_onMemberUpdate_thunk(void* self, char *name, char *hostip_cstr, int port);
import "C"

import (
	"context"
	"errors"
	"fmt"
	"log"
	"net"
	"net/url"
	"os"
	"path/filepath"
	"strconv"
	"time"
	"unsafe"

	"go.etcd.io/etcd/etcdserver/api/rafthttp"
	"go.etcd.io/etcd/etcdserver/etcdserverpb"

	"go.etcd.io/etcd/clientv3"
	"go.etcd.io/etcd/embed"
	"go.etcd.io/etcd/etcdserver/api/membership"
	"go.etcd.io/etcd/pkg/types"
)

type CurrentMembers struct {
	members      []*membership.Member
	appliedIndex uint64
}

type OmnisciEtcd struct {
	etcdServer         *embed.Etcd
	etcdCpp            unsafe.Pointer
	leaderName         string
	name               string
	initialPeerUrlsmap string
	currentMembers     CurrentMembers
	memberStarted      bool
}

func (that *CurrentMembers) isUpdated(member *membership.Member, appliedIndex uint64) bool {

	savedMember := findServerMember(&that.members, member.Name)
	if nil == savedMember || !arePeerUrlsEqual(savedMember, member) || that.appliedIndex != appliedIndex {
		return true
	}
	return false
}

func (that *OmnisciEtcd) shutdown() error {
	if that.etcdServer == nil {
		return errors.New("no running etcd detected")
	}

	etcdStopped := that.etcdServer.Server.StopNotify()
	that.etcdServer.Close()
	<-etcdStopped
	that.etcdServer = nil
	return nil
}

// TODO Use port-1, change for release
func decrementPorts(initialPeerUrlsmap string) []string {

	urlMap, _ := types.NewURLsMap(initialPeerUrlsmap)
	returns := []string{}

	for _, v := range urlMap {
		var urlMinus1 = v[0]
		decrementPort(&urlMinus1)
		urlStr := urlMinus1.String()
		returns = append(returns, urlStr)
	}

	return returns
}

func getClient(initialPeerUrlsmap string) (*clientv3.Client, error) {

	var endPoints = decrementPorts(initialPeerUrlsmap)

	cfg := clientv3.Config{Endpoints: endPoints, DialTimeout: 2 * time.Second, DialKeepAliveTime: 2 * time.Second, DialKeepAliveTimeout: 6 * time.Second}

	var c, eCln = clientv3.New(cfg)

	return c, eCln
}

func findServerMember(members *[]*membership.Member, name string) *membership.Member {

	var returns *membership.Member
	for i := 0; i < len(*members); i++ {
		if name == (*members)[i].Name {
			returns = (*members)[i]
			break
		}
	}
	return returns
}

func findClientMember(members *[]*etcdserverpb.Member, name string) *etcdserverpb.Member {

	var returns *etcdserverpb.Member
	for i := 0; i < len(*members); i++ {
		if name == (*members)[i].Name {
			returns = (*members)[i]
			break
		}
	}
	return returns
}

func isEndpointRunning(name string,
	initialPeerUrlsmap string) bool {
	var returns = true
	var err error
	var ctx context.Context
	var cancel context.CancelFunc

	var c, eCln = getClient(initialPeerUrlsmap)

	if eCln == nil {
		defer c.Close()
		ctx, cancel = context.WithTimeout(context.Background(), rafthttp.ConnWriteTimeout)
		err = c.Sync(ctx)
		cancel()
		if err == nil {
			ctx, cancel = context.WithTimeout(context.Background(), rafthttp.ConnWriteTimeout)
			var members *clientv3.MemberListResponse
			members, err = c.MemberList(ctx)
			cancel()
			if err == nil {
				var m = findClientMember(&members.Members, name)
				if nil != m {
					if len(m.ClientURLs) > 0 {
						ep := m.ClientURLs[0]
						ctx, cancel = context.WithTimeout(context.Background(), rafthttp.ConnWriteTimeout)
						_, err := c.Status(ctx, ep)
						cancel()
						if nil == err {
							returns = true
						} else {
							returns = false
						}
					}
				}
			} else {
				log.Println("Can't get member list")
			}
		} else {
			log.Println("Can't Synch member list ")
			returns = false
		}

	} else {
		log.Fatal(eCln)
	}

	return returns
}

func (that *OmnisciEtcd) findNextAggregator() types.ID {
	var members = that.etcdServer.Server.Cluster().Members()
	var aggregator *membership.Member

	for _, m := range members {
		if m.Name == that.leaderName {
			aggregator = m
			break
		}
	}
	var returns = aggregator.ID
	return returns
}

func (that *OmnisciEtcd) getCurrentMemberURL(name string) *url.URL {
	var returns url.URL

	if nil == that.currentMembers.members {
		that.currentMembers.getUpdatedMembers(that.etcdServer)
	}

	for i := 0; i < len(that.currentMembers.members); i++ {
		if name == that.currentMembers.members[i].Name {
			// Use the client advetise URL, because the peer url is updated
			// during startup. This call chain is used at startup to
			// detect the dynmic IP of the nodes
			peerURLStr := that.currentMembers.members[i].ClientURLs[0]
			peerURL, _ := url.Parse(peerURLStr)
			returns = *peerURL
			break
		}
	}

	return &returns
}

func (that *OmnisciEtcd) resign() {
	var nextID = that.findNextAggregator()
	if nextID != that.etcdServer.Server.ID() {
		var nextName = that.etcdServer.Server.Cluster().Member(nextID).Attributes.Name
		log.Println("Asking to move the leader from ", that.name, " to ", nextName)
		tm := omniSciEtcd.etcdServer.Server.Cfg.ReqTimeout()
		ctx, cancel := context.WithTimeout(context.TODO(), tm)
		err := omniSciEtcd.etcdServer.Server.MoveLeader(ctx, omniSciEtcd.etcdServer.Server.Lead(), uint64(nextID))
		cancel()
		log.Println("Got MoveLeader from ", that.name, " to ", nextName, ", ", err)
	}
}

func (that *OmnisciEtcd) notifyOnLeader() {
	var notified = false
	for {
		if that.etcdServer == nil {
			break
		}

		if that.etcdServer.Server.ID() == that.etcdServer.Server.Leader() {
			if that.leaderName == that.name {
				if !notified {
					notified = true
					C.etcd_onLeader_thunk(that.etcdCpp)
				}
			} else { // Can't be the leader
				that.resign()
			}
		} else {
			notified = false
		}
		time.Sleep(200 * time.Millisecond)
	}
}

func (that *OmnisciEtcd) notifyOnMemberUpdate() {

	for {
		if that.etcdServer == nil {
			break
		}

		updatedMembers := that.getUpdatedMembers()

		if len(updatedMembers) > 0 && that.memberStarted {
			// Better fix will be provided via BE-4286, for now call sleep
			// Here is the sequence of events for slow nodes
			// The node starts and sends memberUpdated(IP) to the cluster
			// Very soon after that, the thrift listeners start, but since the machine is slow, it takes time.
			// The notification reaches the other clients before the thrift listeners start, triggering an
			// avalanche of update failures and state issues.
			// 500 ms wait during notification update addresses this issue
			time.Sleep(500 * time.Millisecond)

			for i := 0; i < len(updatedMembers); i++ {
				m := updatedMembers[i]
				name := (*m).Name
				peerURLStr := (*m).PeerURLs[0]
				peerURL, _ := url.Parse(peerURLStr)

				// TODO Override for now the peerUrl argument
				host, portStr, _ := net.SplitHostPort(peerURL.Host)
				port, _ := strconv.Atoi(portStr)
				var portCint C.int

				portCint = C.int(port)

				nameCStr := C.CString(name)
				hostIPCstr := C.CString(host)

				C.etcd_onMemberUpdate_thunk(that.etcdCpp, nameCStr, hostIPCstr, portCint)
			}
		}
		time.Sleep(100 * time.Millisecond)
	}
}

func arePeerUrlsEqual(left *membership.Member, right *membership.Member) bool {
	returns := false

	// Only one is used/filled, not sure id the API actually uses multi URL's
	if len((*left).PeerURLs) > 0 && len((*right).PeerURLs) > 0 && (*left).PeerURLs[0] == (*right).PeerURLs[0] {
		returns = true
	}
	return returns
}

func (that *CurrentMembers) getUpdatedMembers(etcd *embed.Etcd) []*membership.Member {
	returns := []*membership.Member{}

	currentAppliedIndex := etcd.Server.AppliedIndex()
	currentMembers := etcd.Server.Cluster().Members()

	for i := 0; i < len(currentMembers); i++ {
		currentMember := currentMembers[i]
		if that.isUpdated(currentMember, currentAppliedIndex) {
			returns = append(returns, currentMember)
		}
	}

	if len(returns) > 0 {
		that.updateCurrentMembers(currentMembers, currentAppliedIndex)
	}

	return returns

}

func (that *CurrentMembers) updateCurrentMembers(currentMembers []*membership.Member, currentAppliedIndex uint64) {

	currentMembersClone := []*membership.Member{}

	for i := 0; i < len(currentMembers); i++ {
		m := currentMembers[i]
		// TODO This is used to prevent a startup crash that is due to
		// etcd not filling the url. It is hard to replicate and fix.
		// Maybe the only solutions is to wait until the cluster is settled
		// which can have other problems
		if len(m.ClientURLs) > 0 {
			currentMembersClone = append(currentMembersClone, (*m).Clone())
		}
	}
	that.members = currentMembersClone
	that.appliedIndex = currentAppliedIndex
}

func (that *OmnisciEtcd) getUpdatedMembers() []*membership.Member {
	return that.currentMembers.getUpdatedMembers(that.etcdServer)
}

var (
	omniSciEtcd OmnisciEtcd
)

func ensureDir(path string) error {
	if _, err := os.Stat(path); err != nil {
		if os.IsNotExist(err) {
			if mkdirErr := os.MkdirAll(path, 0700); mkdirErr != nil {
				return mkdirErr
			}
		} else {
			return err
		}
	}
	fi, err := os.Stat(path)
	if err != nil {
		return err
	}
	if !fi.IsDir() {
		return fmt.Errorf("path exists and is not directory - %s", path)
	}
	return nil
}

func setHost(in *url.URL, newHost string) {

	_, port, _ := net.SplitHostPort(in.Host)
	var sPort = ""
	if "" != port {
		var iport, _ = strconv.Atoi(port)
		sPort = ":" + strconv.Itoa(iport)
	}
	in.Host = newHost + sPort
}

func setHostPort(in *url.URL, newHost string, newPort string) {

	var sPort = ""
	if "" != newPort {
		var iport, _ = strconv.Atoi(newPort)
		sPort = ":" + strconv.Itoa(iport)
	}
	in.Host = newHost + sPort
}

// TODO Fow now use port-1 for Peer port, consider changing it for release
func decrementPort(in *url.URL) {

	host, port, _ := net.SplitHostPort(in.Host)
	if "" != port {
		var iport, _ = strconv.Atoi(port)
		iport--
		var sPort = strconv.Itoa(iport)
		var sHost = host + ":" + sPort
		in.Host = sHost
	}
}

func incrementPort(in *url.URL) {

	host, port, _ := net.SplitHostPort(in.Host)
	if "" != port {
		var iport, _ = strconv.Atoi(port)
		iport++
		var sPort = strconv.Itoa(iport)
		var sHost = host + ":" + sPort
		in.Host = sHost
	}
}

func convertToClientURL(initialURL *url.URL) *url.URL {
	var returns = *initialURL

	return &returns
}

func convertToPeerURL(initialURL *url.URL) *url.URL {
	var returns = *initialURL

	decrementPort(&returns)

	return &returns
}

func convertToOmniSciURL(peerURL *url.URL) *url.URL {
	var returns = *peerURL

	incrementPort(&returns)
	incrementPort(&returns)

	return &returns
}

func closeOnFailure(that *embed.Etcd) {

	for i := range that.Clients {
		if that.Clients[i] != nil {
			that.Clients[i].Close()
		}
	}

	if that.Server != nil {
		that.Server.Stop()
	}

	for i := range that.Peers {
		if that.Peers[i] != nil {
			that.Peers[i].Close()
		}
	}

}

func newEtcd(stateDir string, etcdCpp unsafe.Pointer,
	name string, initialPeerUrlsmap string,
	leaderName string, hostIP string,
	startupTimeout uint) error {
	if omniSciEtcd.etcdServer != nil {
		return errors.New("etcd is already running")
	}

	cfg := embed.NewConfig()
	cfgDir := filepath.Join(stateDir, "etcd", "data")
	walDir := filepath.Join(stateDir, "etcd", "wal")
	cfg.Dir = cfgDir
	cfg.Logger = "zap"
	//	cfg.LogPkgLevels = "*=E" // TODO Deprecated , remove at some point
	cfg.WalDir = walDir
	// TO Remove before the release
	cfg.Debug = true

	if "" != name {
		cfg.Name = name
	}

	urlMap, _ := types.NewURLsMap(initialPeerUrlsmap)

	var nodeURLs = urlMap[name]

	if nil != nodeURLs {

		var url0 = nodeURLs[0]
		var urlMinus1 = url0
		decrementPort(&urlMinus1)

		var urls0 = []url.URL{url0}
		var listenIP = "0.0.0.0"

		var LCUrls = []url.URL{urlMinus1}
		setHost(&LCUrls[0], listenIP)
		cfg.LCUrls = LCUrls

		var ACUrls = []url.URL{urlMinus1}
		setHost(&ACUrls[0], hostIP)
		cfg.ACUrls = ACUrls

		var LPUrls = []url.URL{url0}
		setHost(&LPUrls[0], listenIP)
		cfg.LPUrls = LPUrls
		cfg.APUrls = urls0

	}

	if "" != initialPeerUrlsmap {
		cfg.InitialCluster = urlMap.String()
	}

	if err := ensureDir(cfgDir); err != nil {
		return err
	}
	if err := ensureDir(walDir); err != nil {
		return err
	}

	e, err := embed.StartEtcd(cfg)
	if err != nil {
		return err
	}

	var waitForStart = time.Duration(startupTimeout)

	select {
	case <-e.Server.ReadyNotify():
		log.Println("Etcd ready: ", name+"="+cfg.LPUrls[0].String())
	case <-time.After(waitForStart * time.Second):
		e.Server.Stop()
		log.Println("Etcd failed to start in seconds, ", waitForStart, ", ", name)
		closeOnFailure(e)
		return fmt.Errorf("Etcd failed to start in %d seconds", waitForStart)
	}
	leader := (leaderName == name)

	omniSciEtcd = OmnisciEtcd{e, etcdCpp, leaderName, name,
		initialPeerUrlsmap, CurrentMembers{nil, e.Server.AppliedIndex()}, false}

	if leader {
		log.Println("Asking to Lead ", name)
		tm := omniSciEtcd.etcdServer.Server.Cfg.ReqTimeout()
		ctx, _ := context.WithTimeout(context.TODO(), tm)
		serverIDUint64 := uint64(omniSciEtcd.etcdServer.Server.ID())
		err := omniSciEtcd.etcdServer.Server.MoveLeader(ctx, omniSciEtcd.etcdServer.Server.Lead(), serverIDUint64)
		if nil != err {
			log.Println("Error to Lead", err)
		}
	}

	return nil
}

//export etcd_start
func etcd_start(basePath string, leaderName string, etcdCpp unsafe.Pointer,
	name string,
	initialPeerUrlsmap string, hostIP string, startupTimeout uint) bool {
	var returns bool

	var e = newEtcd(basePath, etcdCpp, name, initialPeerUrlsmap, leaderName, hostIP, startupTimeout)

	if nil == e {
		go omniSciEtcd.notifyOnLeader()
		go omniSciEtcd.notifyOnMemberUpdate()
	} else {
		log.Println("etcd did not start, ", name, "error, ", e)
	}

	returns = (nil == e)

	return returns
}

//export etcd_destructor
func etcd_destructor() {
	if nil != omniSciEtcd.etcdServer {
		omniSciEtcd.shutdown()
	}
}

//export etcd_is_endpoint_running
func etcd_is_endpoint_running(name string,
	initialPeerUrlsmap string) bool {
	var returns bool

	returns = isEndpointRunning(name, initialPeerUrlsmap)

	return returns
}

//export etcd__member_started
func etcd__member_started() {
	omniSciEtcd.memberStarted = true
}

//export etcd_get_current_member_port
func etcd_get_current_member_port(name string) C.int {

	var memberURL = omniSciEtcd.getCurrentMemberURL(name)
	var omniSciURL = convertToOmniSciURL(memberURL)

	_, portStr, _ := net.SplitHostPort(omniSciURL.Host)

	var iport, _ = strconv.Atoi(portStr)

	return C.int(iport)
}

// Retrieve the member ip during the startup
//export etcd_get_current_member_ip
func etcd_get_current_member_ip(name string) *C.char {

	var memberURL = omniSciEtcd.getCurrentMemberURL(name)
	var omniSciURL = convertToOmniSciURL(memberURL)

	host, _, _ := net.SplitHostPort(omniSciURL.Host)

	return C.CString(host)
}

//export etcd_update_member
func etcd_update_member(name string,
	initialPeerUrlsmap string, hostIP string, hostPort string) bool {
	returns := false

	var err error
	var c *clientv3.Client

	c, err = getClient(initialPeerUrlsmap)

	if err == nil {
		defer c.Close()

		var ctx context.Context
		var cancel context.CancelFunc

		if err == nil {
			defer c.Close()
			ctx, cancel = context.WithTimeout(context.Background(), rafthttp.ConnWriteTimeout)

			var members *clientv3.MemberListResponse
			members, err = c.MemberList(ctx)
			cancel()

			if nil == err {
				var member = findClientMember(&members.Members, name)
				if nil != member {
					if len(member.PeerURLs) > 0 {
						var peerURLStr = member.PeerURLs[0]
						var peerURL *url.URL
						peerURL, err = url.Parse(peerURLStr)
						if nil == err {
							setHostPort(peerURL, hostIP, hostPort)
							peerURLStr = peerURL.String()
							ctx, cancel = context.WithTimeout(context.Background(), rafthttp.ConnWriteTimeout)
							_, err = c.MemberUpdate(ctx, member.GetID(), []string{peerURLStr})
							cancel()
							if nil == err {
								returns = true
								// fmt.Println("Etcd_update_member ", name, " from ", initialPeerUrlsmap, " host ", hostIP, " peerUrl ", peerURLStr)
							} else {
								returns = false
							}
						}
					}
				}
			}
		}

	}

	return returns
}
